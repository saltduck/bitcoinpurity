// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license.
use crate::{
    model::Job,
    runtime::{stopped, Config, Share, Shared},
    wire::{protocol_error, Result},
};
use futures_util::{SinkExt, StreamExt};
use serde_json::{json, Value};
use std::{
    collections::{HashMap, HashSet, VecDeque},
    net::{IpAddr, SocketAddr},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc, Mutex,
    },
    time::{Duration, Instant},
};
use stratum_core::{
    bitcoin::Target, stratum_translation::sv2_to_sv1::build_sv1_set_difficulty_from_sv2_target,
};
use tokio::{
    net::{TcpListener, TcpStream},
    sync::{mpsc, oneshot, watch},
    task::JoinSet,
    time::{sleep, sleep_until, timeout},
};
use tokio_util::codec::{Framed, LinesCodec};
// Connection limits are counted per source: an IPv4 address, or an IPv6 /64,
// since one IPv6 allocation spans many addresses. Mirrors the DATUM listener.
fn limit_key(ip: IpAddr) -> IpAddr {
    match ip {
        IpAddr::V4(_) => ip,
        IpAddr::V6(a) => match a.to_ipv4_mapped() {
            Some(mapped) => IpAddr::V4(mapped),
            None => IpAddr::V6((u128::from(a) & !u128::from(u64::MAX)).into()),
        },
    }
}
// Connections per source and the serials in use. A serial is the client's
// extranonce prefix, so it is unique among connected clients and free for
// reuse once its client is gone.
#[derive(Default)]
struct Slots {
    per_source: HashMap<IpAddr, usize>,
    serials: HashSet<u32>,
    last_serial: u32,
}
impl Slots {
    // Terminates: far fewer than 2^32 clients are connected.
    fn take_serial(&mut self) -> u32 {
        loop {
            self.last_serial = self.last_serial.wrapping_add(1);
            if self.serials.insert(self.last_serial) {
                return self.last_serial;
            }
        }
    }
}
// A connection that has not authorized yet, oldest first.
struct Unauthorized {
    source: IpAddr,
    authorized: Arc<AtomicBool>,
    task: tokio::task::AbortHandle,
}
// Make room in a full listener: close the oldest connection that has not
// authorized, of one source if given. Authorized miners are never closed.
fn close_oldest_unauthorized(waiting: &mut VecDeque<Unauthorized>, source: Option<IpAddr>) -> bool {
    waiting.retain(|c| !c.authorized.load(Ordering::Relaxed) && !c.task.is_finished());
    let Some(index) = waiting.iter().position(|c| source.is_none_or(|s| c.source == s)) else {
        return false;
    };
    if let Some(client) = waiting.remove(index) {
        client.task.abort();
    }
    true
}
struct ClientGuard {
    shared: Arc<Shared>,
    slots: Arc<Mutex<Slots>>,
    source: IpAddr,
    serial: u32,
    authorized: Arc<AtomicBool>,
    subscribed: Arc<AtomicBool>,
}
impl Drop for ClientGuard {
    fn drop(&mut self) {
        let mut slots = self.slots.lock().unwrap_or_else(|p| p.into_inner());
        slots.serials.remove(&self.serial);
        if let Some(n) = slots.per_source.get_mut(&self.source) {
            *n -= 1;
            if *n == 0 {
                slots.per_source.remove(&self.source);
            }
        }
        drop(slots);
        self.shared.update(|s| {
            s.clients -= 1;
            if self.subscribed.load(Ordering::Relaxed) {
                s.subscribed_clients -= 1;
            }
            if self.authorized.load(Ordering::Relaxed) {
                s.authorized_clients -= 1;
            }
        });
    }
}
// Mirrors the DATUM listener: five failed authorizations from one IPv4 address or IPv6 /64
// within a minute block further attempts from it for a minute.
const AUTH_FAILURE_LIMIT: u32 = 5;
const AUTH_WINDOW: Duration = Duration::from_secs(60);
const AUTH_COOLDOWN: Duration = Duration::from_secs(60);
const AUTH_TRACKED_ADDRESSES: usize = 1024;
#[derive(Default)]
pub(crate) struct AuthFailures(Mutex<HashMap<IpAddr, (Instant, u32, Option<Instant>)>>);
impl AuthFailures {
    fn source(ip: IpAddr) -> IpAddr {
        match ip {
            IpAddr::V6(v6) => match v6.to_ipv4_mapped() {
                Some(v4) => IpAddr::V4(v4),
                None => IpAddr::V6((u128::from(v6) & (u128::MAX << 64)).into()),
            },
            v4 => v4,
        }
    }
    fn blocked(&self, ip: IpAddr) -> bool {
        let entries = self.0.lock().unwrap_or_else(|p| p.into_inner());
        let now = Instant::now();
        match entries.get(&Self::source(ip)) {
            Some(entry) => entry.2.is_some_and(|until| now < until),
            None => entries.len() >= AUTH_TRACKED_ADDRESSES
                && entries.values().all(|e| e.2.is_some_and(|until| now < until)),
        }
    }
    fn record(&self, ip: IpAddr) {
        let ip = Self::source(ip);
        let mut entries = self.0.lock().unwrap_or_else(|p| p.into_inner());
        let now = Instant::now();
        if entries.len() >= AUTH_TRACKED_ADDRESSES && !entries.contains_key(&ip) {
            let oldest = entries.iter()
                .filter(|(_, e)| !e.2.is_some_and(|until| now < until))
                .min_by_key(|(_, e)| e.0)
                .map(|(k, _)| *k);
            let Some(oldest) = oldest else { return };
            entries.remove(&oldest);
        }
        let entry = entries.entry(ip).or_insert((now, 0, None));
        if entry.2.is_some_and(|until| now < until) {
            return;
        }
        if now.duration_since(entry.0) >= AUTH_WINDOW {
            *entry = (now, 0, None);
        }
        entry.1 += 1;
        if entry.1 >= AUTH_FAILURE_LIMIT {
            entry.2 = Some(now + AUTH_COOLDOWN);
        }
    }
}
// Loopback, private and link-local sources, including IPv4-mapped IPv6. Mirrors
// the DATUM listener.
fn is_local_source(ip: IpAddr) -> bool {
    let v4 = |a: std::net::Ipv4Addr| a.is_loopback() || a.is_private() || a.is_link_local();
    match ip {
        IpAddr::V4(a) => v4(a),
        IpAddr::V6(a) => match a.to_ipv4_mapped() {
            Some(mapped) => v4(mapped),
            None => a.is_loopback() || (a.segments()[0] & 0xfe00) == 0xfc00 || (a.segments()[0] & 0xffc0) == 0xfe80,
        },
    }
}
// Without authentication the listener serves only local networks.
fn source_allowed(auth: bool, ip: IpAddr) -> bool {
    auth || is_local_source(ip)
}
// Compare secrets without an early exit on the first differing byte.
fn secret_eq(a: &str, b: &str) -> bool {
    let (a, b) = (a.as_bytes(), b.as_bytes());
    let mut diff = (a.len() ^ b.len()) as u64;
    for i in 0..a.len().max(b.len()) {
        diff |= u64::from(a.get(i).copied().unwrap_or(0) ^ b.get(i).copied().unwrap_or(0));
    }
    diff == 0
}
async fn work(job: &Job, out: &mpsc::Sender<Value>) -> Result<()> {
    let difficulty = build_sv1_set_difficulty_from_sv2_target(Target::from_le_bytes(job.target))
        .map_err(|_| protocol_error())?;
    out.send(serde_json::to_value(difficulty).map_err(|_| protocol_error())?)
        .await
        .map_err(|_| protocol_error())?;
    out.send(job.notify.clone())
        .await
        .map_err(|_| protocol_error())?;
    Ok(())
}
// Accept errors are per connection (ECONNABORTED, pending network errors) or
// transient resource limits (EMFILE/ENFILE); the pause bounds retry spinning.
const ACCEPT_RETRY: Duration = Duration::from_millis(100);
pub(crate) trait Acceptor {
    async fn accept(&mut self) -> std::io::Result<(TcpStream, SocketAddr)>;
}
impl Acceptor for TcpListener {
    async fn accept(&mut self) -> std::io::Result<(TcpStream, SocketAddr)> {
        TcpListener::accept(self).await
    }
}
pub(crate) async fn serve(
    mut listener: impl Acceptor,
    cfg: Config,
    jobs: watch::Receiver<Option<Arc<Job>>>,
    shares: mpsc::Sender<Share>,
    shared: Arc<Shared>,
) {
    let slots = Arc::new(Mutex::new(Slots::default()));
    let auth_failures = Arc::new(AuthFailures::default());
    let mut tasks = JoinSet::new();
    let mut waiting: VecDeque<Unauthorized> = VecDeque::new();
    loop {
        tokio::select! {
            _=stopped(&shared)=>break,
            _=tasks.join_next(),if !tasks.is_empty()=>{}
            accepted=listener.accept()=> {
                let (socket,address)=match accepted {
                    Ok(accepted)=>accepted,
                    Err(_)=>{
                        tokio::select! {_=stopped(&shared)=>break,_=sleep(ACCEPT_RETRY)=>{}}
                        continue;
                    }
                };
                if !source_allowed(cfg.auth, address.ip()) {drop(socket);continue;}
                let source=limit_key(address.ip());
                let (count,per_source)={
                    let slots=slots.lock().unwrap_or_else(|p|p.into_inner());
                    (slots.per_source.values().sum::<usize>(),*slots.per_source.get(&source).unwrap_or(&0))
                };
                let source_full=per_source>=cfg.max_per_ip;
                if (source_full || count>=cfg.max_clients) && !close_oldest_unauthorized(&mut waiting,source_full.then_some(source)) {drop(socket);continue;}
                let serial={
                    let mut slots=slots.lock().unwrap_or_else(|p|p.into_inner());
                    *slots.per_source.entry(source).or_insert(0)+=1;
                    slots.take_serial()
                };
                shared.update(|s|s.clients+=1);
                let authorized=Arc::new(AtomicBool::new(false));
                let subscribed=Arc::new(AtomicBool::new(false));
                let guard=ClientGuard{shared:shared.clone(),slots:slots.clone(),source,serial,authorized:authorized.clone(),subscribed:subscribed.clone()};
                let cfg=cfg.clone();let jobs=jobs.clone();let shares=shares.clone();let state=shared.clone();let failures=auth_failures.clone();
                let task=tasks.spawn({let authorized=authorized.clone();async move {
                    let _guard=guard;
                    let _=client(socket,serial,cfg,jobs,shares,state,authorized,subscribed,failures,source).await;
                }});
                waiting.push_back(Unauthorized{source,authorized,task});
                // Let a closed client release its slot before the next accept.
                tokio::task::yield_now().await;
            }
        }
    }
    tasks.abort_all();
    while tasks.join_next().await.is_some() {}
}
async fn client(
    socket: TcpStream,
    serial: u32,
    cfg: Config,
    mut jobs: watch::Receiver<Option<Arc<Job>>>,
    shares: mpsc::Sender<Share>,
    shared: Arc<Shared>,
    authorized: Arc<AtomicBool>,
    subscribed_state: Arc<AtomicBool>,
    auth_failures: Arc<AuthFailures>,
    ip: IpAddr,
) -> Result<()> {
    socket.set_nodelay(true)?;
    let (mut writer, mut reader) =
        Framed::new(socket, LinesCodec::new_with_max_length(16384)).split();
    let (out, mut outgoing) = mpsc::channel::<Value>(64);
    let (close, mut closing) = oneshot::channel::<()>();
    let writes = async {
        loop {
            let value = tokio::select! {
                value = outgoing.recv() => value,
                _ = &mut closing => {
                    while let Ok(value) = outgoing.try_recv() {
                        timeout(Duration::from_secs(5), writer.send(value.to_string())).await.map_err(|_|protocol_error())?.map_err(|_|protocol_error())?;
                    }
                    return Ok::<_, std::io::Error>(());
                }
            };
            let Some(value) = value else { return Ok::<_, std::io::Error>(()); };
            timeout(Duration::from_secs(5), writer.send(value.to_string()))
                .await
                .map_err(|_| protocol_error())?
                .map_err(|_| protocol_error())?;
        }
    };
    let reads = async {
        let mut subscribed = false;
        let mut mask = 0u32;
        let mut known: VecDeque<Arc<Job>> = VecDeque::new();
        let deadline = tokio::time::Instant::now() + Duration::from_secs(10);
        let mut window = Instant::now();
        let mut requests = 0;
        loop {
            tokio::select! {
                _=sleep_until(deadline),if !subscribed || !authorized.load(Ordering::Relaxed)=>return Err(protocol_error()),
                changed=jobs.changed()=> {
                    changed.map_err(|_|protocol_error())?;
                    let Some(job)=jobs.borrow().clone() else {
                        known.clear();
                        if subscribed {return Err(protocol_error());}
                        continue;
                    };
                    if subscribed && authorized.load(Ordering::Relaxed) {
                        work(&job,&out).await?;known.push_back(job);
                        while known.len()>16 {known.pop_front();}
                    }
                }
                line=reader.next()=> {
                    let line=line.ok_or_else(protocol_error)?.map_err(|_|protocol_error())?;
                    if window.elapsed()>Duration::from_secs(1) {requests=0;window=Instant::now();}
                    requests+=1;if requests>64 {return Err(protocol_error());}
                    let request:Value=serde_json::from_str(&line).map_err(|_|protocol_error())?;
                    let id=request["id"].clone();
                    let params=&request["params"];
                    let mut response=json!({"id":id,"result":true,"error":null});
                    let job=jobs.borrow().clone();
                    match request["method"].as_str().ok_or_else(protocol_error)? {
                        "mining.subscribe"=> {
                            if subscribed {return Err(protocol_error());}
                            let Some(job)=job.as_ref() else {
                                response["result"]=Value::Null;
                                response["error"]=json!([20,"Upstream work unavailable",null]);
                                out.send(response).await.map_err(|_|protocol_error())?;
                                let _ = close.send(());
                                return std::future::pending::<Result<()>>().await;
                            };
                            let mut prefix=job.extranonce_prefix.clone();prefix.extend_from_slice(&serial.to_le_bytes());
                            response["result"]=json!([[["mining.set_difficulty",format!("{serial:x}")],["mining.notify",format!("{serial:x}")]],hex::encode(prefix),job.rollable_size-4]);
                            subscribed=true;
                            subscribed_state.store(true, Ordering::Relaxed);
                            shared.update(|s|s.subscribed_clients+=1);
                        }
                        "mining.authorize"=> {
                            let name=params[0].as_str().ok_or_else(protocol_error)?;
                            let password=params[1].as_str().ok_or_else(protocol_error)?;
                            let valid_name=name==cfg.user || name.strip_prefix(&(cfg.user.clone()+".")).is_some_and(|s|!s.is_empty());
                            let allowed=!cfg.auth || (!auth_failures.blocked(ip) && valid_name && secret_eq(password,&cfg.password));
                            response["result"]=json!(allowed);
                            if !allowed {
                                if cfg.auth {auth_failures.record(ip);}
                                out.send(response).await.map_err(|_|protocol_error())?;
                                continue;
                            }
                            if !authorized.swap(true,Ordering::Relaxed) {shared.update(|s|s.authorized_clients+=1);}
                        }
                        "mining.configure"=> {
                            let requested=params[0].as_array().is_some_and(|a|a.iter().any(|x|x=="version-rolling"));
                            let offered=params[1]["version-rolling.mask"].as_str().unwrap_or("1fffe000");
                            let proposed=u32::from_str_radix(offered,16).map_err(|_|protocol_error())? & 0x1fffe000;
                            let minimum=params[1]["version-rolling.min-bit-count"].as_u64().unwrap_or(0);
                            let allowed=requested && proposed.count_ones() as u64>=minimum;
                            mask=if allowed {proposed}else{0};
                            response["result"]=json!({"version-rolling":allowed,"version-rolling.mask":format!("{mask:08x}")});
                        }
                        "mining.extranonce.subscribe"=>{}
                        "mining.submit"=> {
                            if !subscribed || !authorized.load(Ordering::Relaxed) {return Err(protocol_error());}
                            let job_id=params[1].as_str().ok_or_else(protocol_error)?;
                            let extra=hex::decode(params[2].as_str().ok_or_else(protocol_error)?).map_err(|_|protocol_error())?;
                            let parse_hex=|v:&Value|->Result<u32> {
                                let s=v.as_str().ok_or_else(protocol_error)?;
                                if s.len()!=8 {return Err(protocol_error());}
                                u32::from_str_radix(s,16).map_err(|_|protocol_error())
                            };
                            let ntime=parse_hex(&params[3])?;let nonce=parse_hex(&params[4])?;
                            if !params[5].is_null() { parse_hex(&params[5])?; }
                            let Some(job)=known.iter().rev().find(|j|j.id()==job_id) else {
                                shared.update(|s|s.rejected_shares+=1);
                                response["result"]=json!(false);response["error"]=json!([21,"Unknown work",null]);
                                out.send(response).await.map_err(|_|protocol_error())?;continue;
                            };
                            if extra.len()!=job.rollable_size-4 {return Err(protocol_error());}
                            let version=if params[5].is_null() {job.template.version}else{
                                let bits=parse_hex(&params[5])?;
                                if mask==0 || bits & !mask!=0 {return Err(protocol_error());}
                                (job.template.version & !mask) | bits
                            };
                            let mut extranonce=serial.to_le_bytes().to_vec();extranonce.extend(extra);
                            let share=Share{id,reply:out.clone(),job:job_id.to_string(),extranonce,version,ntime,nonce};
                            if let Err(error)=shares.try_send(share) {shared.reject(error.into_inner());}
                            continue;
                        }
                        _=>{response["result"]=Value::Null;response["error"]=json!([20,"Unsupported method",null]);}
                    }
                    out.send(response).await.map_err(|_|protocol_error())?;
                    if subscribed && authorized.load(Ordering::Relaxed) &&
                        matches!(request["method"].as_str(),Some("mining.subscribe"|"mining.authorize")) {
                        if let Some(job)=job {work(&job,&out).await?;known.push_back(job);}
                        while known.len()>16 {known.pop_front();}
                    }
                }
            }
        }
    };
    tokio::select! {_=stopped(&shared)=>Ok(()),result=reads=>result,result=writes=>result}
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::model::Status;
    use tokio::io::{AsyncBufReadExt, AsyncWriteExt, BufReader};
    struct Flaky {
        listener: TcpListener,
        failures: usize,
    }
    impl Acceptor for Flaky {
        async fn accept(&mut self) -> std::io::Result<(TcpStream, SocketAddr)> {
            if self.failures > 0 {
                self.failures -= 1;
                return Err(std::io::ErrorKind::ConnectionAborted.into());
            }
            self.listener.accept().await
        }
    }
    #[tokio::test]
    async fn accept_errors_do_not_stop_the_listener() {
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let address = listener.local_addr().unwrap();
        let cfg: Config = serde_json::from_value(json!({"listen":"127.0.0.1:0","pool":"127.0.0.1:1","jds":"127.0.0.1:1",
            "pool_key":"79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798",
            "jds_key":"79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798","identity":"test"}))
        .unwrap();
        let (_jobs, job_receiver) = watch::channel(None);
        let (shares, _receiver) = mpsc::channel(1);
        let shared = Arc::new(Shared::new(Status::default()));
        let server = tokio::spawn(serve(
            Flaky { listener, failures: 3 },
            cfg,
            job_receiver,
            shares,
            shared.clone(),
        ));
        let mut socket = TcpStream::connect(address).await.unwrap();
        socket
            .write_all(b"{\"id\":1,\"method\":\"mining.subscribe\",\"params\":[]}\n")
            .await
            .unwrap();
        let mut line = String::new();
        timeout(Duration::from_secs(5), BufReader::new(&mut socket).read_line(&mut line))
            .await
            .expect("listener must keep accepting after accept errors")
            .unwrap();
        assert!(line.contains("Upstream work unavailable"), "{line}");
        shared.stop.store(true, Ordering::Release);
        timeout(Duration::from_secs(5), server).await.unwrap().unwrap();
    }
    fn test_config(max_clients: usize, max_per_ip: usize) -> Config {
        serde_json::from_value(json!({"listen":"127.0.0.1:0","pool":"127.0.0.1:1","jds":"127.0.0.1:1",
            "pool_key":"79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798",
            "jds_key":"79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798","identity":"test",
            "max_clients":max_clients,"max_per_ip":max_per_ip}))
        .unwrap()
    }
    async fn request(socket: &mut TcpStream, line: &str) -> String {
        socket.write_all(line.as_bytes()).await.unwrap();
        let mut reply = String::new();
        timeout(Duration::from_secs(5), BufReader::new(socket).read_line(&mut reply))
            .await
            .expect("no reply in time")
            .unwrap();
        reply
    }
    #[tokio::test]
    async fn full_listener_makes_room_by_closing_the_oldest_unauthorized_client() {
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let address = listener.local_addr().unwrap();
        let (_jobs, job_receiver) = watch::channel(None);
        let (shares, _receiver) = mpsc::channel(1);
        let shared = Arc::new(Shared::new(Status::default()));
        let server = tokio::spawn(serve(listener, test_config(2, 2), job_receiver, shares, shared.clone()));
        const AUTHORIZE: &str = "{\"id\":1,\"method\":\"mining.authorize\",\"params\":[\"a\",\"b\"]}\n";
        const SUBSCRIBE: &str = "{\"id\":2,\"method\":\"mining.subscribe\",\"params\":[]}\n";

        let mut authorized = TcpStream::connect(address).await.unwrap();
        assert!(request(&mut authorized, AUTHORIZE).await.contains("\"result\":true"));
        let mut idle = TcpStream::connect(address).await.unwrap();
        // Both slots are taken. The next client gets the slot of the idle one.
        let mut newcomer = TcpStream::connect(address).await.unwrap();
        assert!(request(&mut newcomer, SUBSCRIBE).await.contains("Upstream work unavailable"));
        let mut byte = [0u8; 1];
        let closed = timeout(Duration::from_secs(5), tokio::io::AsyncReadExt::read(&mut idle, &mut byte)).await.unwrap();
        assert!(matches!(closed, Ok(0) | Err(_)), "the idle client must be closed");
        // The authorized client keeps its slot.
        assert!(request(&mut authorized, AUTHORIZE).await.contains("\"result\":true"));

        shared.stop.store(true, Ordering::Release);
        timeout(Duration::from_secs(5), server).await.unwrap().unwrap();
    }
    #[test]
    fn limits_are_keyed_by_ipv4_address_or_ipv6_prefix() {
        let key = |s: &str| limit_key(s.parse().unwrap());
        assert_eq!(key("2001:db8:1:2::1"), key("2001:db8:1:2:ffff:ffff:ffff:ffff"));
        assert_eq!(key("2001:db8:1:2::1"), "2001:db8:1:2::".parse::<IpAddr>().unwrap());
        assert_ne!(key("2001:db8:1:2::1"), key("2001:db8:1:3::1"));
        assert_eq!(key("::ffff:192.0.2.7"), key("192.0.2.7"));
        assert_ne!(key("192.0.2.7"), key("192.0.2.8"));
    }
    #[test]
    fn serials_wrap_and_skip_the_ones_in_use() {
        let mut slots = Slots { last_serial: u32::MAX - 1, ..Slots::default() };
        slots.serials.extend([u32::MAX, 0]);
        assert_eq!(slots.take_serial(), 1);
        assert_eq!(slots.take_serial(), 2);
        slots.serials.remove(&1);
        slots.last_serial = 0;
        assert_eq!(slots.take_serial(), 1);
    }
    #[test]
    fn sources_without_authentication_are_local_only() {
        for local in ["127.0.0.1", "10.1.2.3", "172.16.0.1", "172.31.255.255", "192.168.1.10", "169.254.3.4",
            "::1", "fc00::1", "fd12:3456::1", "fe80::1", "::ffff:192.168.1.10", "::ffff:127.0.0.1"] {
            let ip: IpAddr = local.parse().unwrap();
            assert!(is_local_source(ip), "{local}");
            assert!(source_allowed(false, ip), "{local}");
        }
        for remote in ["8.8.8.8", "172.15.255.255", "172.32.0.1", "192.169.0.1", "100.64.0.1", "0.0.0.0",
            "2001:db8::1", "fec0::1", "::ffff:8.8.8.8", "::"] {
            let ip: IpAddr = remote.parse().unwrap();
            assert!(!is_local_source(ip), "{remote}");
            assert!(!source_allowed(false, ip), "{remote}");
            assert!(source_allowed(true, ip), "{remote}");
        }
    }
    #[test]
    fn secret_comparison_requires_exact_match() {
        assert!(secret_eq("hunter2", "hunter2"));
        assert!(secret_eq("", ""));
        assert!(!secret_eq("hunter2", "hunter3"));
        assert!(!secret_eq("hunter2", "hunter22"));
        assert!(!secret_eq("hunter2", ""));
    }
    #[test]
    fn repeated_auth_failures_block_the_address() {
        let failures = AuthFailures::default();
        let ip: IpAddr = "192.0.2.1".parse().unwrap();
        let other: IpAddr = "192.0.2.2".parse().unwrap();
        for _ in 0..AUTH_FAILURE_LIMIT - 1 {
            failures.record(ip);
            assert!(!failures.blocked(ip));
        }
        failures.record(ip);
        assert!(failures.blocked(ip));
        assert!(!failures.blocked(other));
    }
    #[test]
    fn cooldown_survives_capacity_and_covers_an_ipv6_prefix() {
        let failures = AuthFailures::default();
        let source: IpAddr = "2001:db8:1::1".parse().unwrap();
        for _ in 0..AUTH_FAILURE_LIMIT {
            failures.record(source);
        }
        assert!(failures.blocked("2001:db8:1::2".parse().unwrap()));
        for i in 0..AUTH_TRACKED_ADDRESSES as u32 {
            failures.record(IpAddr::from(i.to_be_bytes()));
        }
        assert!(failures.blocked(source));
        assert!(!failures.blocked("2001:db8:2::1".parse().unwrap()));
    }

    #[test]
    fn saturated_cooldowns_expire_and_mapped_addresses_share_a_slot() {
        let failures = AuthFailures::default();
        for i in 0..AUTH_TRACKED_ADDRESSES as u32 {
            for _ in 0..AUTH_FAILURE_LIMIT {
                failures.record(IpAddr::from(i.to_be_bytes()));
            }
        }
        let other = "192.0.2.10".parse().unwrap();
        assert!(failures.blocked(other));
        failures.record(other);
        let ip = IpAddr::from(1u32.to_be_bytes());
        assert!(failures.blocked("::ffff:0.0.0.1".parse().unwrap()));
        failures.0.lock().unwrap().get_mut(&ip).unwrap().2 = Some(Instant::now());
        assert!(!failures.blocked(other));
    }
    #[test]
    fn auth_failure_tracking_is_bounded() {
        let failures = AuthFailures::default();
        for i in 0..(AUTH_TRACKED_ADDRESSES as u32 + 10) {
            failures.record(IpAddr::from(i.to_be_bytes()));
        }
        assert!(failures.0.lock().unwrap().len() <= AUTH_TRACKED_ADDRESSES);
    }
}
