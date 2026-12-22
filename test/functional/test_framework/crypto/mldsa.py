#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test-only pure Python ML-DSA-65 (FIPS 204).

WARNING: This code is slow, uses bad randomness, does not properly protect
keys, and is trivially vulnerable to side channel attacks. Do not use for
anything but tests."""

import hashlib
import json
import os
import unittest

Q = 8380417
D = 13
K = 6
L = 5
ETA = 4
TAU = 49
BETA = TAU * ETA
GAMMA1 = 1 << 19
GAMMA2 = (Q - 1) // 32
OMEGA = 55
CTILDE_SIZE = 48

PUBKEY_SIZE = 32 + K * 320
SECKEY_SIZE = 32 + 32 + 64 + (L + K) * 128 + K * 416
SIGNATURE_SIZE = CTILDE_SIZE + L * 640 + OMEGA + K

# Powers of the 512th root of unity 1753 in bit-reversed order.
ZETAS = [pow(1753, int(f"{i:08b}"[::-1], 2), Q) for i in range(256)]
INV_256 = pow(256, -1, Q)


def shake256(data, size):
    return hashlib.shake_256(data).digest(size)


def centered(r, modulus):
    """The representative of r modulo modulus in (-modulus/2, modulus/2]."""
    r %= modulus
    return r - modulus if r > modulus // 2 else r


def ntt(w):
    w = list(w)
    m = 0
    length = 128
    while length >= 1:
        for start in range(0, 256, 2 * length):
            m += 1
            z = ZETAS[m]
            for j in range(start, start + length):
                t = z * w[j + length] % Q
                w[j + length] = (w[j] - t) % Q
                w[j] = (w[j] + t) % Q
        length //= 2
    return w


def inv_ntt(w):
    w = list(w)
    m = 256
    length = 1
    while length < 256:
        for start in range(0, 256, 2 * length):
            m -= 1
            z = -ZETAS[m]
            for j in range(start, start + length):
                t = w[j]
                w[j] = (t + w[j + length]) % Q
                w[j + length] = z * (t - w[j + length]) % Q
        length *= 2
    return [x * INV_256 % Q for x in w]


def poly_add(a, b):
    return [(x + y) % Q for x, y in zip(a, b)]


def poly_sub(a, b):
    return [(x - y) % Q for x, y in zip(a, b)]


def poly_mul(a, b):
    """Multiplication of two polynomials in the NTT domain."""
    return [x * y % Q for x, y in zip(a, b)]


def matrix_mul(a_hat, v_hat):
    result = []
    for row in a_hat:
        acc = [0] * 256
        for a, v in zip(row, v_hat):
            acc = poly_add(acc, poly_mul(a, v))
        result.append(acc)
    return result


def inf_norm(vec):
    return max(abs(centered(x, Q)) for poly in vec for x in poly)


def pack(values, bits):
    """Concatenate non-negative integers of the given bit width, little endian."""
    acc = 0
    for i, value in enumerate(values):
        acc |= value << (i * bits)
    return acc.to_bytes((len(values) * bits + 7) // 8, 'little')


def unpack(data, bits, count=256):
    acc = int.from_bytes(data, 'little')
    mask = (1 << bits) - 1
    return [(acc >> (i * bits)) & mask for i in range(count)]


def expand_a(rho):
    def rej_ntt_poly(seed):
        stream = hashlib.shake_128(seed).digest(3 * 512)
        coeffs = []
        pos = 0
        while len(coeffs) < 256:
            if pos + 3 > len(stream):
                stream = hashlib.shake_128(seed).digest(2 * len(stream))
            z = stream[pos] | (stream[pos + 1] << 8) | ((stream[pos + 2] & 0x7f) << 16)
            pos += 3
            if z < Q:
                coeffs.append(z)
        return coeffs
    return [[rej_ntt_poly(rho + bytes([s, r])) for s in range(L)] for r in range(K)]


def expand_s(rho_prime):
    def rej_bounded_poly(seed):
        stream = shake256(seed, 512)
        coeffs = []
        pos = 0
        while len(coeffs) < 256:
            if pos >= len(stream):
                stream = shake256(seed, 2 * len(stream))
            for half in (stream[pos] & 15, stream[pos] >> 4):
                if half < 9 and len(coeffs) < 256:
                    coeffs.append((ETA - half) % Q)
            pos += 1
        return coeffs
    s1 = [rej_bounded_poly(rho_prime + r.to_bytes(2, 'little')) for r in range(L)]
    s2 = [rej_bounded_poly(rho_prime + (r + L).to_bytes(2, 'little')) for r in range(K)]
    return s1, s2


def expand_mask(rho, kappa):
    return [[(GAMMA1 - x) % Q for x in unpack(shake256(rho + (kappa + r).to_bytes(2, 'little'), 640), 20)]
            for r in range(L)]


def sample_in_ball(ctilde):
    stream = shake256(ctilde, 8 + 1024)
    signs = int.from_bytes(stream[:8], 'little')
    pos = 8
    c = [0] * 256
    for i in range(256 - TAU, 256):
        while stream[pos] > i:
            pos += 1
        j = stream[pos]
        pos += 1
        c[i] = c[j]
        c[j] = Q - 1 if (signs >> (i + TAU - 256)) & 1 else 1
    return c


def power2round(r):
    r0 = centered(r, 1 << D)
    return (r - r0) >> D, r0


def decompose(r):
    r0 = centered(r, 2 * GAMMA2)
    if r - r0 == Q - 1:
        return 0, r0 - 1
    return (r - r0) // (2 * GAMMA2), r0


def use_hint(hint, r):
    r1, r0 = decompose(r)
    if not hint:
        return r1
    return (r1 + 1) % 16 if r0 > 0 else (r1 - 1) % 16


def w1_encode(w1):
    return b''.join(pack(poly, 4) for poly in w1)


def keygen(seed):
    """Derive (public key, secret key) from a 32-byte seed (ML-DSA.KeyGen_internal)."""
    assert len(seed) == 32
    expanded = shake256(seed + bytes([K, L]), 128)
    rho, rho_prime, key = expanded[:32], expanded[32:96], expanded[96:]
    a_hat = expand_a(rho)
    s1, s2 = expand_s(rho_prime)
    t = [poly_add(inv_ntt(p), e) for p, e in zip(matrix_mul(a_hat, [ntt(p) for p in s1]), s2)]
    t1, t0 = [], []
    for poly in t:
        high, low = zip(*(power2round(x) for x in poly))
        t1.append(high)
        t0.append(low)
    pk = rho + b''.join(pack(poly, 10) for poly in t1)
    sk = rho + key + shake256(pk, 64)
    sk += b''.join(pack([(ETA - centered(x, Q)) for x in poly], 4) for poly in s1 + s2)
    sk += b''.join(pack([(1 << (D - 1)) - x for x in poly], 13) for poly in t0)
    return pk, sk


def sign_internal(sk, message_prime, rnd):
    assert len(sk) == SECKEY_SIZE and len(rnd) == 32
    rho, key, tr = sk[:32], sk[32:64], sk[64:128]
    pos = 128
    s = []
    for _ in range(L + K):
        s.append([(ETA - x) % Q for x in unpack(sk[pos:pos + 128], 4)])
        pos += 128
    t0 = []
    for _ in range(K):
        t0.append([((1 << (D - 1)) - x) % Q for x in unpack(sk[pos:pos + 416], 13)])
        pos += 416
    s1_hat = [ntt(p) for p in s[:L]]
    s2_hat = [ntt(p) for p in s[L:]]
    t0_hat = [ntt(p) for p in t0]
    a_hat = expand_a(rho)
    mu = shake256(tr + message_prime, 64)
    rho_pp = shake256(key + rnd + mu, 64)
    kappa = 0
    while True:
        y = expand_mask(rho_pp, kappa)
        kappa += L
        w = [inv_ntt(p) for p in matrix_mul(a_hat, [ntt(p) for p in y])]
        w1 = [[decompose(x)[0] for x in poly] for poly in w]
        ctilde = shake256(mu + w1_encode(w1), CTILDE_SIZE)
        c_hat = ntt(sample_in_ball(ctilde))
        z = [poly_add(yp, inv_ntt(poly_mul(c_hat, sp))) for yp, sp in zip(y, s1_hat)]
        r = [poly_sub(wp, inv_ntt(poly_mul(c_hat, sp))) for wp, sp in zip(w, s2_hat)]
        r0 = [[decompose(x)[1] % Q for x in poly] for poly in r]
        if inf_norm(z) >= GAMMA1 - BETA or inf_norm(r0) >= GAMMA2 - BETA:
            continue
        ct0 = [inv_ntt(poly_mul(c_hat, tp)) for tp in t0_hat]
        if inf_norm(ct0) >= GAMMA2:
            continue
        hint = [[decompose(x)[0] != decompose((x + e) % Q)[0] for x, e in zip(rp, cp)]
                for rp, cp in zip(r, ct0)]
        if sum(sum(poly) for poly in hint) > OMEGA:
            continue
        sig = ctilde + b''.join(pack([GAMMA1 - centered(x, Q) for x in poly], 20) for poly in z)
        positions = bytearray(OMEGA + K)
        index = 0
        for i, poly in enumerate(hint):
            for j, bit in enumerate(poly):
                if bit:
                    positions[index] = j
                    index += 1
            positions[OMEGA + i] = index
        return sig + bytes(positions)


def decode_hint(data):
    hint = [[False] * 256 for _ in range(K)]
    index = 0
    for i in range(K):
        end = data[OMEGA + i]
        if end < index or end > OMEGA:
            return None
        first = index
        while index < end:
            if index > first and data[index - 1] >= data[index]:
                return None
            hint[i][data[index]] = True
            index += 1
    if any(data[index:OMEGA]):
        return None
    return hint


def verify_internal(pk, message_prime, sig):
    if len(pk) != PUBKEY_SIZE or len(sig) != SIGNATURE_SIZE:
        return False
    rho = pk[:32]
    t1 = [unpack(pk[32 + 320 * i:32 + 320 * (i + 1)], 10) for i in range(K)]
    ctilde = sig[:CTILDE_SIZE]
    z = [[(GAMMA1 - x) % Q for x in unpack(sig[CTILDE_SIZE + 640 * i:CTILDE_SIZE + 640 * (i + 1)], 20)]
         for i in range(L)]
    hint = decode_hint(sig[CTILDE_SIZE + 640 * L:])
    if hint is None or inf_norm(z) >= GAMMA1 - BETA:
        return False
    mu = shake256(shake256(pk, 64) + message_prime, 64)
    c_hat = ntt(sample_in_ball(ctilde))
    az = matrix_mul(expand_a(rho), [ntt(p) for p in z])
    w1 = []
    for az_poly, t1_poly, hint_poly in zip(az, t1, hint):
        ct1 = poly_mul(c_hat, ntt([x << D for x in t1_poly]))
        w_approx = inv_ntt(poly_sub(az_poly, ct1))
        w1.append([use_hint(h, x) for h, x in zip(hint_poly, w_approx)])
    return ctilde == shake256(mu + w1_encode(w1), CTILDE_SIZE)


def domain_prefix(context):
    assert len(context) <= 255
    return bytes([0, len(context)]) + context


def sign(sk, message, context=b'', rnd=bytes(32)):
    """Sign with the pure interface. The default all-zero rnd is the deterministic variant."""
    return sign_internal(sk, domain_prefix(context) + message, rnd)


def verify(pk, message, sig, context=b''):
    """Verify with the pure interface (ML-DSA.Verify)."""
    return len(context) <= 255 and verify_internal(pk, domain_prefix(context) + message, sig)


class TestFrameworkMLDSA(unittest.TestCase):
    """NIST ACVP-Server vectors for ML-DSA-65 (commit 3adf083): key generation,
    and the external interface in pure mode for signing and verification."""

    @classmethod
    def setUpClass(cls):
        vectors_file = os.path.join(os.path.dirname(os.path.realpath(__file__)), 'mldsa65_test_vectors.json')
        with open(vectors_file, encoding='utf8') as f:
            cls.vectors = json.load(f)

    def test_sizes(self):
        self.assertEqual((PUBKEY_SIZE, SECKEY_SIZE, SIGNATURE_SIZE), (1952, 4032, 3309))

    def test_keygen(self):
        self.assertTrue(self.vectors['keygen'])
        for seed, pk, sk in self.vectors['keygen']:
            self.assertEqual(keygen(bytes.fromhex(seed)), (bytes.fromhex(pk), bytes.fromhex(sk)))

    def test_sign(self):
        self.assertTrue(self.vectors['siggen'])
        for sk, message, context, rnd, sig in self.vectors['siggen']:
            self.assertEqual(sign(bytes.fromhex(sk), bytes.fromhex(message), bytes.fromhex(context), bytes.fromhex(rnd)).hex(), sig)

    def test_verify(self):
        results = []
        for pk, message, context, sig, expected in self.vectors['sigver']:
            results.append(expected)
            self.assertEqual(verify(bytes.fromhex(pk), bytes.fromhex(message), bytes.fromhex(sig), bytes.fromhex(context)), expected)
        self.assertTrue(True in results and False in results)

    def test_roundtrip(self):
        pk, sk = keygen(bytes(range(32)))
        message = bytes(32)
        sig = sign(sk, message)
        self.assertTrue(verify(pk, message, sig))
        self.assertFalse(verify(pk, message + b'\x00', sig))
        self.assertFalse(verify(pk, message, sig, b'context'))
        self.assertFalse(verify(pk, message, sig[:-1]))
        self.assertFalse(verify(pk, message, sig[:100] + bytes([sig[100] ^ 1]) + sig[101:]))
