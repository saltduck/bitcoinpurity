// Copyright (c) 2025 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/officialnetwork.h>
#include <qt/packagedownloader.h>

#include <qt/guiutil.h>

#include <chainparams.h>
#include <common/args.h>
#include <crypto/sha256.h>
#include <util/fs.h>
#include <util/fs_helpers.h>
#include <util/strencodings.h>
#include <util/zip.h>

#include <univalue.h>

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QDateTime>
#include <QEventLoop>
#include <QFont>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QTimer>
#include <QTemporaryDir>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <optional>
#include <string_view>
#include <set>
#include <vector>
#include <utility>

namespace {

//! Restart the download when no bytes arrive for this long.
static constexpr qint64 STALL_TIMEOUT_MS{45'000};
//! Maximum resume attempts when the server ignores byte-range requests.
//! How often to refresh the UI while hashing or extracting large archives.
static constexpr uint64_t HASH_PROGRESS_BYTES{64ULL << 20};

using ProgressPumpFn = std::function<void(int percent, const QString& detail)>;

bool HashFileSha256(const fs::path& path, uint256& hash_out, uint64_t total_bytes, const ProgressPumpFn& pump = {})
{
    CSHA256 hasher;
    std::ifstream file{path, std::ios::binary};
    if (!file) return false;
    std::array<unsigned char, 1 << 16> buffer{};
    uint64_t processed{0};
    uint64_t last_pump{0};
    while (file) {
        file.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
        const std::streamsize bytes = file.gcount();
        if (bytes > 0) {
            hasher.Write(buffer.data(), static_cast<size_t>(bytes));
            processed += static_cast<uint64_t>(bytes);
            if (pump && total_bytes > 0 && processed - last_pump >= HASH_PROGRESS_BYTES) {
                const int percent = static_cast<int>(processed * 100 / total_bytes);
                pump(percent, QString());
                last_pump = processed;
            }
        }
    }
    if (!file.eof() && file.fail()) return false;
    hasher.Finalize(hash_out.begin());
    if (pump) pump(100, QString());
    return true;
}

uint64_t GetFileSize(const fs::path& path)
{
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    return ec ? 0 : size;
}

bool TruncateFile(const fs::path& path, uint64_t size)
{
    QFile file(GUIUtil::PathToQString(path));
    if (!file.open(QIODevice::ReadWrite)) return false;
    return file.resize(static_cast<qint64>(size));
}

std::string StandardSha256Hex(const uint256& hash)
{
    return HexStr(Span<const uint8_t>(hash.begin(), hash.size()));
}

std::optional<UniValue> ReadPackageManifest(const fs::path& datadir)
{
    const fs::path manifest_path = datadir / "bitcoinpurity-package.json";
    if (!fs::exists(manifest_path) || fs::file_size(manifest_path) > 64 * 1024) return std::nullopt;
    std::ifstream manifest_file{manifest_path};
    if (!manifest_file) return std::nullopt;
    const std::string contents((std::istreambuf_iterator<char>(manifest_file)), std::istreambuf_iterator<char>());
    UniValue json;
    if (!json.read(contents)) return std::nullopt;
    return json;
}

bool WritePackageManifest(const fs::path& datadir, const OfficialDataPackage& package, QString& error)
{
    UniValue json(UniValue::VOBJ);
    json.pushKV("id", package.id);
    json.pushKV("snapshot_height", package.snapshot_height);
    json.pushKV("base_blockhash", package.base_blockhash.GetHex());
    json.pushKV("prune_mib", package.prune_mib);

    const fs::path manifest_path = datadir / "bitcoinpurity-package.json";
    std::ofstream out{manifest_path};
    if (!out) {
        error = QObject::tr("Could not write the package manifest.");
        return false;
    }
    out << json.write(2, 0) << '\n';
    if (!out) {
        error = QObject::tr("Could not write the package manifest.");
        return false;
    }
    return true;
}

bool ValidateExtractedPackage(const fs::path& datadir, const OfficialDataPackage& package, QString& error)
{
    if (!fs::exists(datadir / "blocks") || !fs::is_directory(datadir / "blocks")) {
        error = QObject::tr("Extracted data is missing the blocks directory.");
        return false;
    }
    if (!fs::exists(datadir / "chainstate") || !fs::is_directory(datadir / "chainstate")) {
        error = QObject::tr("Extracted data is missing the chainstate directory.");
        return false;
    }
    if (!fs::exists(datadir / "chainstate" / "CURRENT")) {
        error = QObject::tr("Extracted chainstate appears incomplete.");
        return false;
    }

    const auto chainparams = CreateChainParams(gArgs, gArgs.GetChainType());
    if (!chainparams || !IsOfficialSnapshotTrusted(*chainparams, package.snapshot_height, package.base_blockhash)) {
        error = QObject::tr("Package snapshot is not valid for this chain.");
        return false;
    }

    auto manifest = ReadPackageManifest(datadir);
    if (!manifest && !fs::exists(datadir / "bitcoinpurity-package.json")) {
        // Published archives may omit bitcoinpurity-package.json. The signed
        // package catalog already supplies id / height / hash.
        if (!WritePackageManifest(datadir, package, error)) return false;
        return true;
    }
    if (!manifest || !manifest->isObject() || JsonHasDuplicateKeys(*manifest)) {
        error = QObject::tr("Extracted data is missing a valid package manifest.");
        return false;
    }

    for (const auto& key : manifest->getKeys()) {
        if (key != "id" && key != "base_blockhash" && key != "snapshot_height" && key != "prune_mib") {
            error = QObject::tr("Unexpected field in package metadata.");
            return false;
        }
    }
    try {
        const std::string id = manifest->exists("id") ? manifest->find_value("id").get_str() : "";
        if (!id.empty() && id != package.id) {
            error = QObject::tr("Package manifest id does not match the selected package.");
            return false;
        }
        if (manifest->exists("base_blockhash")) {
            const auto hash = uint256::FromUserHex(manifest->find_value("base_blockhash").get_str());
            if (!hash || *hash != package.base_blockhash) {
                error = QObject::tr("Package base block hash does not match the expected value.");
                return false;
            }
        }
        if (manifest->exists("snapshot_height")) {
            const int height = manifest->find_value("snapshot_height").getInt<int>();
            if (height != package.snapshot_height) {
                error = QObject::tr("Package snapshot height does not match the expected value.");
                return false;
            }
        }
    } catch (const std::runtime_error&) {
        error = QObject::tr("Invalid package metadata field.");
        return false;
    }
    return true;
}

bool PathEndsWithIgnoreCase(const fs::path& path, std::string_view suffix)
{
    const std::string name = fs::PathToString(path.filename());
    if (name.size() < suffix.size()) return false;
    return std::equal(suffix.rbegin(), suffix.rend(), name.rbegin(), [](char a, char b) {
        return ToLower(a) == ToLower(b);
    });
}

std::optional<std::vector<std::string>> ListZipEntryNames(const fs::path& archive_path, QString& error)
{
    std::string native_error;
    auto entries = ZipListEntries(archive_path, native_error);
    if (!entries) {
        error = native_error.empty()
            ? QObject::tr("Could not read archive contents.")
            : QString::fromStdString(native_error);
        return std::nullopt;
    }
    return entries;
}

bool ExtractArchive(const fs::path& archive_path, const fs::path& datadir, QString& error, const ProgressPumpFn& pump = {})
{
    if (!PathEndsWithIgnoreCase(archive_path, ".zip")) {
        error = QObject::tr("Official data packages must be .zip archives.");
        return false;
    }

    if (pump) pump(-1, QObject::tr("Reading archive layout…"));

    QString list_error;
    const auto entries = ListZipEntryNames(archive_path, list_error);
    if (!entries) {
        error = list_error;
        return false;
    }

    constexpr std::string_view marker{"chainstate/CURRENT"};
    std::optional<std::string_view> prefix;
    for (const std::string_view name : *entries) {
        if ((name != marker && !name.ends_with("/chainstate/CURRENT")) || !IsZipArchiveEntryPathSafe(name)) {
            continue;
        }
        const auto candidate = name.substr(0, name.size() - marker.size());
        if (prefix && *prefix != candidate) {
            error = QObject::tr("Archive has multiple chainstate roots.");
            return false;
        }
        prefix = candidate;
    }
    if (!prefix) {
        error = QObject::tr("Archive is missing chainstate/CURRENT.");
        return false;
    }
    std::set<std::string_view> remaining;
    for (const std::string_view name : *entries) {
        if (name.starts_with(*prefix) && IsZipArchiveEntryPathSafe(name) &&
            IsOfficialPackageEntry(name.substr(prefix->size()))) {
            remaining.insert(name);
        }
    }
    // Consume each allowed name once so a later duplicate cannot overwrite it.
    const auto skip = [&](std::string_view name) { return remaining.erase(name) == 0; };
    const int strip_components = std::count(prefix->begin(), prefix->end(), '/');

    if (pump) pump(-1, QObject::tr("Extracting archive…"));

    std::string extract_error;
    if (!ZipExtractTo(archive_path, datadir, strip_components, skip, extract_error,
                      [&](uint64_t) {
                          if (pump) pump(-1, QString());
                      })) {
        error = extract_error.empty()
            ? QObject::tr("Archive extraction failed.")
            : QString::fromStdString(extract_error);
        return false;
    }

    return true;
}

std::optional<uint64_t> ParseContentRangeTotal(const QByteArray& header)
{
    const QString value = QString::fromUtf8(header);
    const int slash = value.lastIndexOf('/');
    if (slash < 0) return std::nullopt;
    bool ok = false;
    const uint64_t total = value.mid(slash + 1).toULongLong(&ok);
    if (!ok || total == 0) return std::nullopt;
    return total;
}

class PackageDownloadDialog : public QDialog
{
    Q_OBJECT

public:
    PackageDownloadDialog(const OfficialDataPackage& package, const fs::path& datadir, const ArgsManager& settings, QWidget* parent)
        : QDialog(parent, GUIUtil::dialog_flags),
          m_package(package),
          m_datadir(datadir)
    {
        setWindowTitle(tr("Downloading official data package"));
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 12, 12, 12);
        layout->setSpacing(10);
        layout->setSizeConstraint(QLayout::SetMinimumSize);

        m_status = new QLabel(tr("Preparing download…"), this);
        m_status->setWordWrap(true);
        m_status->setMinimumWidth(480);
        m_status->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::MinimumExpanding);
        m_status->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        layout->addWidget(m_status);

        m_progress_percent = new QLabel(QStringLiteral("0.0%"), this);
        m_progress_percent->setAlignment(Qt::AlignHCenter);
        QFont percent_font = m_progress_percent->font();
        percent_font.setBold(true);
        percent_font.setPointSize(percent_font.pointSize() + 1);
        m_progress_percent->setFont(percent_font);
        m_progress_percent->setVisible(false);
        layout->addWidget(m_progress_percent);

        m_progress = new QProgressBar(this);
        m_progress->setRange(0, 100);
        m_progress->setValue(0);
        m_progress->setMinimum(0);
        m_progress->setMaximum(100);
        m_progress->setMinimumHeight(24);
        m_progress->setFixedHeight(24);
        m_progress->setTextVisible(true);
        m_progress->setFormat(QStringLiteral("%p%"));
        m_progress->setStyleSheet(
            "QProgressBar {"
            "  border: 1px solid #a0a0a0;"
            "  border-radius: 5px;"
            "  background-color: #ececec;"
            "  text-align: center;"
            "  color: #222;"
            "}"
            "QProgressBar::chunk {"
            "  background-color: #007aff;"
            "  border-radius: 4px;"
            "}");
        layout->addWidget(m_progress);

        m_progress_stats = new QLabel(this);
        m_progress_stats->setAlignment(Qt::AlignHCenter);
        m_progress_stats->setVisible(false);
        layout->addWidget(m_progress_stats);

        m_progress_eta = new QLabel(this);
        m_progress_eta->setAlignment(Qt::AlignHCenter);
        m_progress_eta->setVisible(false);
        layout->addWidget(m_progress_eta);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::rejected, this, &PackageDownloadDialog::onCancel);
        layout->addWidget(buttons);

        setMinimumSize(520, 210);
        resize(minimumSize());

        m_manager = new QNetworkAccessManager(this);
        m_progress_timer = new QTimer(this);
        m_progress_timer->setInterval(250);
        connect(m_progress_timer, &QTimer::timeout, this, &PackageDownloadDialog::updateProgress);

        const bool local_file = m_package.trust_policy == OfficialPackageTrustPolicy::LOCAL &&
            QUrl(QString::fromStdString(m_package.download_uri)).isLocalFile();
        const bool network_allowed = local_file || ConfigureOfficialNetwork(*m_manager, settings);
        QTimer::singleShot(0, this, [this, network_allowed] {
            if (!network_allowed) {
                fail(tr("Cannot use the configured network for official downloads."));
                return;
            }
            if (m_package.trust_policy == OfficialPackageTrustPolicy::REMOTE_SIGNED &&
                !PackageRedirectAllowed({}, QUrl(QString::fromStdString(m_package.download_uri)))) {
                fail(tr("The selected package download URL is not allowed."));
                return;
            }

            if (!preparePaths()) return;
            probeDownload();
        });
    }

    bool succeeded() const { return m_success; }
    QString lastError() const { return m_last_error; }

private Q_SLOTS:
    void onCancel()
    {
        m_cancelled = true;
        abortActiveDownload();
        saveDownloadMeta();
        reject();
    }

    void updateProgress()
    {
        if (m_total_bytes == 0) return;
        updateDownloadProgressDisplay();
        checkDownloadStall();
    }

private:
    QString formatDownloadProgressText(uint64_t received, uint64_t total) const
    {
        const double percent = total > 0 ? received * 100.0 / total : 0.0;
        return tr("%1% complete — %2 of %3")
            .arg(QString::number(percent, 'f', 1))
            .arg(FormatArchiveSize(received))
            .arg(FormatArchiveSize(total));
    }

    void updateDownloadProgressDisplay()
    {
        const uint64_t received = downloadedBytes();
        const double percent = m_total_bytes > 0 ? received * 100.0 / m_total_bytes : 0.0;
        const int percent_int = static_cast<int>(percent);
        m_progress->setRange(0, 100);
        m_progress->setValue(percent_int);
        m_progress_percent->setText(tr("%1%").arg(QString::number(percent, 'f', 1)));
        m_progress_stats->setText(formatDownloadProgressText(received, m_total_bytes));

        const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();
        const qint64 interval_ms = now_ms - m_last_progress_ms;
        if (interval_ms >= 500) {
            const uint64_t delta_bytes = received > m_last_progress_bytes ? received - m_last_progress_bytes : 0;
            if (delta_bytes > 0) {
                const double instant_speed = delta_bytes * 1000.0 / interval_ms;
                m_smoothed_bytes_per_sec = m_smoothed_bytes_per_sec <= 0
                    ? instant_speed
                    : m_smoothed_bytes_per_sec * 0.7 + instant_speed * 0.3;
            }
            m_last_progress_bytes = received;
            m_last_progress_ms = now_ms;
        }

        if (received >= m_total_bytes) {
            m_progress_eta->setText(tr("Finishing download…"));
        } else if (m_smoothed_bytes_per_sec > 0) {
            const uint64_t remaining_bytes = m_total_bytes - received;
            const qint64 eta_seconds = static_cast<qint64>(remaining_bytes / m_smoothed_bytes_per_sec);
            m_progress_eta->setText(tr("%1 remaining at %2/s")
                .arg(FormatRemainingTime(eta_seconds))
                .arg(FormatTransferRate(m_smoothed_bytes_per_sec)));
        } else {
            m_progress_eta->setText(tr("Estimating time remaining…"));
        }
    }

    void refreshDownloadProgressLayout()
    {
        layout()->activate();
        adjustSize();
        if (height() < minimumHeight()) {
            resize(width(), minimumHeight());
        }
    }

    void showDownloadProgressUi(bool visible)
    {
        m_progress->setVisible(visible);
        m_progress_percent->setVisible(visible);
        m_progress_stats->setVisible(visible);
        m_progress_eta->setVisible(visible);
        if (visible) {
            refreshDownloadProgressLayout();
        }
    }

    void beginProcessingPhase(const QString& status, const QString& detail)
    {
        showDownloadProgressUi(true);
        setStatusText(status);
        m_progress->setRange(0, 0);
        m_progress_percent->setText(QString());
        m_progress_stats->setText(detail);
        m_progress_eta->setText(tr("Please wait…"));
        refreshDownloadProgressLayout();
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }

    void updateProcessingPhase(int percent, const QString& detail)
    {
        if (percent < 0) {
            m_progress->setRange(0, 0);
            m_progress_percent->setText(QString());
        } else {
            m_progress->setRange(0, 100);
            m_progress->setValue(percent);
            m_progress_percent->setText(tr("%1%").arg(percent));
        }
        if (!detail.isEmpty()) {
            m_progress_stats->setText(detail);
        }
        m_progress_eta->setText(tr("Please wait…"));
        refreshDownloadProgressLayout();
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }

    void resetDownloadProgressMetrics()
    {
        const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();
        m_last_progress_ms = now_ms;
        m_last_progress_bytes = downloadedBytes();
        m_smoothed_bytes_per_sec = 0;
        m_stall_checkpoint_bytes = m_last_progress_bytes;
        m_stall_checkpoint_ms = now_ms;
        showDownloadProgressUi(true);
        updateDownloadProgressDisplay();
    }

    void resetStallCheckpoint()
    {
        m_stall_checkpoint_bytes = downloadedBytes();
        m_stall_checkpoint_ms = QDateTime::currentMSecsSinceEpoch();
    }

    void checkDownloadStall()
    {
        if (m_cancelled || !m_download_reply || downloadedBytes() >= m_total_bytes) return;

        const uint64_t received = downloadedBytes();
        const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();
        if (received > m_stall_checkpoint_bytes) {
            m_stall_checkpoint_bytes = received;
            m_stall_checkpoint_ms = now_ms;
            return;
        }

        if (now_ms - m_stall_checkpoint_ms < STALL_TIMEOUT_MS) return;

        m_stall_checkpoint_ms = now_ms;
        setStatusText(tr("Download stalled, retrying…"));
        startDownload();
    }

    static QString FormatTransferRate(double bytes_per_sec)
    {
        return FormatArchiveSize(static_cast<quint64>(bytes_per_sec));
    }

    QString FormatRemainingTime(qint64 seconds) const
    {
        if (seconds < 0) {
            return tr("Unknown time");
        }
        if (seconds < 60) {
            return tr("Less than a minute");
        }
        const qint64 hours = seconds / 3600;
        const qint64 minutes = (seconds % 3600) / 60;
        if (hours > 0) {
            return tr("About %1 h %2 m").arg(hours).arg(minutes);
        }
        return tr("About %1 minutes").arg(minutes);
    }

    void setStatusText(const QString& text)
    {
        m_status->setText(text);
        m_status->updateGeometry();
        layout()->activate();
        adjustSize();
        if (height() < minimumHeight()) {
            resize(width(), minimumHeight());
        }
    }

    static QString FormatArchiveSize(quint64 bytes)
    {
        static constexpr quint64 GB_BYTES = 1024ULL * 1024 * 1024;
        if (bytes >= GB_BYTES) {
            return tr("%1 GB").arg(QString::number(bytes / static_cast<double>(GB_BYTES), 'f', 1));
        }
        static constexpr quint64 MB_BYTES = 1024ULL * 1024;
        return tr("%1 MB").arg(bytes / MB_BYTES);
    }

    void promptDeleteDownloadedArchive()
    {
        if (!fs::exists(m_download_path)) return;

        const uint64_t file_size = GetFileSize(m_download_path);
        const QString archive_name = GUIUtil::PathToQString(m_download_path.filename());
        const auto answer = QMessageBox::question(
            this,
            tr("Delete downloaded archive?"),
            tr("The official data package was installed successfully.\n\nDelete %1 (%2) to free disk space?")
                .arg(archive_name)
                .arg(FormatArchiveSize(file_size)),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::Yes);

        if (answer == QMessageBox::Yes) {
            std::error_code ec;
            fs::remove(m_download_path, ec);
        }
    }

    bool preparePaths()
    {
        m_download_dir = m_datadir / ".package-download";
        if (fs::is_symlink(fs::symlink_status(m_download_dir))) {
            fail(tr("The package cache must be a local directory."));
            return false;
        }
        try {
            fs::create_directories(m_download_dir);
        } catch (const fs::filesystem_error&) {
            fail(tr("Cannot create the package download cache."));
            return false;
        }
        const auto name = PackageCacheFilename(QUrl(QString::fromStdString(m_package.download_uri)), m_package.archive_sha256);
        m_download_path = m_download_dir / GUIUtil::QStringToPath(name);
        m_meta_path = fs::PathFromString(fs::PathToString(m_download_path) + ".download.json");
        for (const auto& path : {m_download_path, m_meta_path}) {
            const auto type = fs::symlink_status(path).type();
            if (type != fs::file_type::not_found && type != fs::file_type::regular) {
                fail(tr("Unsafe package cache file."));
                return false;
            }
        }
        return true;
    }

    void checkRedirects(QNetworkReply* reply)
    {
        if (m_package.trust_policy == OfficialPackageTrustPolicy::LOCAL) return;
        connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& target) {
            if (PackageRedirectAllowed(reply->url(), target)) reply->redirectAllowed();
            else reply->abort();
        });
    }

    bool destinationAllowed(QNetworkReply* reply) const
    {
        return m_package.trust_policy == OfficialPackageTrustPolicy::LOCAL || PackageRedirectAllowed(reply->url(), reply->url());
    }

    QNetworkRequest makeDownloadRequest() const
    {
        QNetworkRequest request(QUrl(QString::fromStdString(m_package.download_uri)));
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, m_package.trust_policy == OfficialPackageTrustPolicy::LOCAL ?
            QNetworkRequest::NoLessSafeRedirectPolicy : QNetworkRequest::UserVerifiedRedirectPolicy);
        return request;
    }

    void fail(const QString& message)
    {
        m_last_error = message;
        setStatusText(message);
        m_success = false;
        abortActiveDownload();
        m_progress_timer->stop();
        reject();
    }

    static std::optional<int> HttpStatusCode(const QNetworkReply* reply)
    {
        if (!reply) return std::nullopt;
        const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        if (!status.isValid()) return std::nullopt;
        return status.toInt();
    }

    static bool HttpStatusOk(const QNetworkReply* reply)
    {
        const auto status = HttpStatusCode(reply);
        return !status || (*status >= 200 && *status < 300);
    }

    static QString HttpStatusMessage(const QNetworkReply* reply, const QString& fallback)
    {
        const auto status = HttpStatusCode(reply);
        if (status && *status >= 400) {
            return QObject::tr("Download server returned HTTP %1.").arg(*status);
        }
        return fallback;
    }

    void abortActiveDownload()
    {
        if (auto* reply = std::exchange(m_probe_reply, nullptr)) {
            disconnect(reply, nullptr, this, nullptr);
            reply->abort();
            reply->deleteLater();
        }
        if (m_download_reply) {
            disconnect(m_download_reply, nullptr, this, nullptr);
            m_download_reply->abort();
            m_download_reply->deleteLater();
            m_download_reply = nullptr;
        }
        m_download_output.close();
    }

    void probeDownload()
    {
        QNetworkRequest request = makeDownloadRequest();
        m_probe_reply = m_manager->head(request);
        checkRedirects(m_probe_reply);
        connect(m_probe_reply, &QNetworkReply::finished, this, &PackageDownloadDialog::onHeadProbeFinished);
    }

    void probeDownloadWithGet()
    {
        QNetworkRequest request = makeDownloadRequest();
        request.setRawHeader("Range", "bytes=0-0");
        m_probe_reply = m_manager->get(request);
        checkRedirects(m_probe_reply);
        m_probe_reply->setReadBufferSize(1);
        connect(m_probe_reply, &QNetworkReply::metaDataChanged, this, [this] {
            if (!m_probe_reply) return;
            const auto status = HttpStatusCode(m_probe_reply);
            if (status && (*status == 200 || *status == 206)) onGetProbeFinished();
        });
        connect(m_probe_reply, &QNetworkReply::finished, this, &PackageDownloadDialog::onGetProbeFinished);
    }

    void startDownloadAfterProbe(uint64_t total_bytes)
    {
        if (m_package.archive_size_bytes > 0) {
            total_bytes = m_package.archive_size_bytes;
        }

        if (total_bytes == 0) {
            fail(tr("Could not determine download size from the server."));
            return;
        }

        m_total_bytes = total_bytes;
        if (!initDownload()) return;

        resetDownloadProgressMetrics();
        setStatusText(tr("Downloading %1…").arg(QString::fromStdString(m_package.id)));
        m_progress_timer->start();
        startDownload();
    }

    void onHeadProbeFinished()
    {
        if (m_cancelled) return;

        uint64_t total_bytes{0};
        bool head_usable{false};

        if (m_probe_reply) {
            if (destinationAllowed(m_probe_reply) && m_probe_reply->error() == QNetworkReply::NoError && HttpStatusOk(m_probe_reply)) {
                const QVariant length_header = m_probe_reply->header(QNetworkRequest::ContentLengthHeader);
                if (length_header.isValid()) {
                    total_bytes = length_header.toULongLong();
                }
                head_usable = total_bytes > 0;
            }
        }

        if (m_probe_reply) {
            m_probe_reply->deleteLater();
            m_probe_reply = nullptr;
        }

        if (head_usable || m_package.archive_size_bytes > 0) {
            startDownloadAfterProbe(total_bytes);
            return;
        }

        probeDownloadWithGet();
    }

    void onGetProbeFinished()
    {
        if (m_cancelled || !m_probe_reply) return;
        QNetworkReply* reply = std::exchange(m_probe_reply, nullptr);
        disconnect(reply, nullptr, this, nullptr);
        const auto status = HttpStatusCode(reply);
        const bool ok = destinationAllowed(reply) && reply->error() == QNetworkReply::NoError && HttpStatusOk(reply);
        const uint64_t total_bytes = status == 206
            ? ParseContentRangeTotal(reply->rawHeader("Content-Range")).value_or(0)
            : reply->header(QNetworkRequest::ContentLengthHeader).toULongLong();
        reply->abort();
        reply->deleteLater();
        if (!ok) {
            fail(tr("Could not probe the package URL."));
            return;
        }
        startDownloadAfterProbe(total_bytes);
    }

    struct DownloadMetaIdentity {
        std::string package_id;
        std::string archive_sha256_hex;
        uint64_t total_bytes{0};
    };

    std::optional<DownloadMetaIdentity> readDownloadMetaIdentity() const
    {
        if (!fs::exists(m_meta_path)) return std::nullopt;
        std::ifstream meta_file{m_meta_path};
        if (!meta_file) return std::nullopt;
        const std::string contents((std::istreambuf_iterator<char>(meta_file)), std::istreambuf_iterator<char>());
        UniValue meta;
        if (!meta.read(contents) || !meta.isObject()) return std::nullopt;

        try {
            DownloadMetaIdentity identity;
            identity.package_id = meta.find_value("package_id").get_str();
            identity.archive_sha256_hex = meta.find_value("archive_sha256").get_str();
            identity.total_bytes = meta.find_value("total_bytes").getInt<uint64_t>();
            return identity;
        } catch (const std::runtime_error&) {
            return std::nullopt;
        }
    }

    bool metaIdentityMatchesPackage(const DownloadMetaIdentity& identity) const
    {
        if (identity.package_id != m_package.id) return false;
        if (identity.archive_sha256_hex != StandardSha256Hex(m_package.archive_sha256)) return false;
        if (identity.total_bytes == m_total_bytes) return true;
        if (m_package.archive_size_bytes > 0 && identity.total_bytes == m_package.archive_size_bytes) {
            return m_total_bytes == m_package.archive_size_bytes || m_total_bytes == 0;
        }
        return false;
    }

    void saveDownloadMeta()
    {
        UniValue meta(UniValue::VOBJ);
        meta.pushKV("package_id", m_package.id);
        meta.pushKV("download_uri", m_package.download_uri);
        meta.pushKV("archive_sha256", StandardSha256Hex(m_package.archive_sha256));
        meta.pushKV("total_bytes", static_cast<int64_t>(m_total_bytes));

        std::ofstream meta_file{m_meta_path};
        if (meta_file) {
            meta_file << meta.write();
        }
    }

    void clearPartialDownload()
    {
        const std::string base = fs::PathToString(m_download_path);
        for (int i = 0; ; ++i) {
            const fs::path part = fs::PathFromString(strprintf("%s.part.%04d", base, i));
            if (!fs::exists(part)) break;
            fs::remove(part);
        }
        fs::remove(m_download_path);
        fs::remove(m_meta_path);
    }

    bool migrateLegacyParallelParts()
    {
        const std::string base = fs::PathToString(m_download_path);
        std::vector<fs::path> parts;
        for (int i = 0; ; ++i) {
            const fs::path part = fs::PathFromString(strprintf("%s.part.%04d", base, i));
            if (!fs::exists(part)) break;
            if (!fs::is_regular_file(fs::symlink_status(part))) {
                fail(tr("Unsafe partial download file."));
                return false;
            }
            parts.push_back(part);
        }
        if (parts.empty()) return true;

        const uint64_t existing = GetFileSize(m_download_path);
        if (existing > 0) {
            for (const fs::path& part : parts) {
                fs::remove(part);
            }
            return true;
        }

        QSaveFile out(GUIUtil::PathToQString(m_download_path));
        if (!out.open(QIODevice::WriteOnly)) {
            fail(tr("Cannot write download file while migrating previous partial download."));
            return false;
        }
        for (const auto& path : parts) {
            QFile part(GUIUtil::PathToQString(path));
            if (!part.open(QIODevice::ReadOnly) || !CopyAvailable(part, out, m_total_bytes)) {
                fail(tr("Failed to migrate a previous partial download."));
                return false;
            }
        }
        if (!out.commit()) {
            fail(tr("Failed to save the migrated partial download."));
            return false;
        }
        for (const auto& path : parts) fs::remove(path);
        return true;
    }

    bool initDownload()
    {
        const uint64_t existing = GetFileSize(m_download_path);
        const auto identity = readDownloadMetaIdentity();
        const bool identity_matches = identity && metaIdentityMatchesPackage(*identity);

        if (identity_matches) {
            if (!migrateLegacyParallelParts()) return false;
        } else if (existing > 0 && existing < m_total_bytes) {
            // Partial download: keep the file unless meta identifies a different package.
            if (identity &&
                (identity->package_id != m_package.id ||
                 identity->archive_sha256_hex != StandardSha256Hex(m_package.archive_sha256))) {
                clearPartialDownload();
            }
        } else if (existing == 0) {
            clearPartialDownload();
        }
        // existing >= m_total_bytes: keep complete file and proceed to verification.

        if (GetFileSize(m_download_path) > m_total_bytes) {
            if (!TruncateFile(m_download_path, m_total_bytes)) {
                fs::remove(m_download_path);
            }
        }

        saveDownloadMeta();
        return true;
    }

    uint64_t downloadedBytes() const
    {
        return std::min(GetFileSize(m_download_path), m_total_bytes);
    }

    void startDownload()
    {
        if (m_download_reply) {
            disconnect(m_download_reply, nullptr, this, nullptr);
            m_download_reply->abort();
            m_download_reply->deleteLater();
            m_download_reply = nullptr;
        }
        m_download_output.close();

        uint64_t existing = GetFileSize(m_download_path);
        if (existing > m_total_bytes) {
            TruncateFile(m_download_path, m_total_bytes);
            existing = m_total_bytes;
        }
        if (existing >= m_total_bytes) {
            onDownloadComplete();
            return;
        }

        m_bytes_at_request_start = existing;
        const bool resuming = existing > 0;

        QNetworkRequest request = makeDownloadRequest();
        if (resuming) {
            request.setRawHeader("Range", QByteArray("bytes=") + QByteArray::number(static_cast<qulonglong>(existing)) + '-');
        }

        m_download_output.setFileName(GUIUtil::PathToQString(m_download_path));
        const QIODevice::OpenMode mode = existing > 0 ? QIODevice::Append : QIODevice::WriteOnly;
        if (!m_download_output.open(mode)) {
            fail(tr("Cannot write to download path."));
            return;
        }

        m_download_reply = m_manager->get(request);
        checkRedirects(m_download_reply);
        m_download_reply->setReadBufferSize(64 * 1024);
        connect(m_download_reply, &QNetworkReply::readyRead, this, [this]() {
            if (m_download_reply && !readDownloadData()) {
                fail(tr("Download exceeded its size limit or could not be written."));
            }
        });
        connect(m_download_reply, &QNetworkReply::finished, this, [this, existing]() {
            onDownloadFinished(existing);
        });

        resetStallCheckpoint();
    }

    bool readDownloadData()
    {
        // If a server ignored Range, discard the old partial file before accepting its full response.
        if (m_bytes_at_request_start && HttpStatusCode(m_download_reply) == 200) {
            if (!m_download_output.resize(0) || !m_download_output.seek(0)) return false;
            m_bytes_at_request_start = 0;
        }
        return CopyAvailable(*m_download_reply, m_download_output, m_total_bytes);
    }

    void onDownloadFinished(uint64_t start_size)
    {
        if (m_cancelled) return;
        if (!m_download_reply) return;

        const QNetworkReply::NetworkError error = m_download_reply->error();
        const QString error_string = m_download_reply->errorString();
        const bool http_ok = destinationAllowed(m_download_reply) && HttpStatusOk(m_download_reply) && readDownloadData() && m_download_output.flush();
        const QString http_error = HttpStatusMessage(m_download_reply, tr("Download failed."));
        m_download_reply->deleteLater();
        m_download_reply = nullptr;
        m_download_output.close();

        if (error != QNetworkReply::NoError) {
            saveDownloadMeta();
            fail(tr("Download failed: %1").arg(error_string));
            return;
        }

        if (!http_ok) {
            saveDownloadMeta();
            fail(http_error);
            return;
        }

        const uint64_t file_size = GetFileSize(m_download_path);
        if (file_size != m_total_bytes) {
            saveDownloadMeta();
            if (file_size <= start_size || file_size > m_total_bytes) {
                fail(tr("The package download did not reach its expected size."));
                return;
            }
            startDownload();
            return;
        }

        onDownloadComplete();
    }

    void onDownloadComplete()
    {
        m_progress_timer->stop();
        fs::remove(m_meta_path);
        verifyAndExtract();
    }

    void verifyAndExtract()
    {
        m_progress_timer->stop();

        const ProgressPumpFn pump = [this](int percent, const QString& detail) {
            updateProcessingPhase(percent, detail);
        };

        beginProcessingPhase(tr("Verifying download…"), tr("Checking file size…"));

        const uint64_t file_size = GetFileSize(m_download_path);
        if (file_size != m_total_bytes) {
            fail(tr("Downloaded file size mismatch: got %1 bytes, expected %2 bytes.")
                .arg(file_size)
                .arg(m_total_bytes));
            return;
        }

        beginProcessingPhase(tr("Verifying download…"), tr("Computing SHA256 hash…"));
        uint256 file_hash;
        if (!HashFileSha256(m_download_path, file_hash, m_total_bytes, [&](int percent, const QString&) {
                updateProcessingPhase(percent, tr("Computing SHA256 hash… %1%").arg(percent));
            })) {
            fail(tr("Could not compute SHA256 hash of the downloaded file."));
            return;
        }
        if (file_hash != m_package.archive_sha256) {
            if (file_size > 0 && file_size < 1024 * 1024) {
                fail(tr("Downloaded file failed hash verification. The server may have returned an error page instead of the archive (got %1 bytes). Check that the download URL is correct and the package is published.")
                    .arg(file_size));
            } else {
                fail(tr("Downloaded file failed hash verification.\n\nExpected: %1\nActual:   %2\n\nIf the download completed fully, the archive_sha256 in the package config may be wrong.")
                    .arg(QString::fromStdString(StandardSha256Hex(m_package.archive_sha256)))
                    .arg(QString::fromStdString(StandardSha256Hex(file_hash))));
            }
            return;
        }

        beginProcessingPhase(tr("Extracting data package…"), tr("This may take several minutes…"));

        QTemporaryDir temp(GUIUtil::PathToQString(m_datadir / ".package-download" / "install-XXXXXX"));
        if (!temp.isValid()) {
            fail(tr("Cannot create installation staging directory."));
            return;
        }
        const fs::path stage = GUIUtil::QStringToPath(temp.path()) / "data";
        QString detail;
        if (!fs::exists(m_datadir / PACKAGE_INSTALL_PENDING)) {
            std::error_code ec;
            if (!fs::create_directory(stage, ec)) {
                fail(tr("Cannot create the staging directory."));
                return;
            }
            if (!ExtractArchive(m_download_path, stage, detail, pump) ||
                !ValidateExtractedPackage(stage, m_package, detail)) {
                fail(detail);
                return;
            }
        }
        std::string publish_error;
        if (!PublishOfficialPackage(stage, m_datadir, file_hash, publish_error)) {
            fail(QString::fromStdString(publish_error));
            return;
        }

        showDownloadProgressUi(true);
        setStatusText(tr("Official data package installed successfully."));
        m_progress->setRange(0, 100);
        m_progress->setValue(100);
        m_progress_percent->setText(tr("100%"));
        m_progress_stats->setText(tr("Installation complete."));
        m_progress_eta->setText(QString());
        QApplication::processEvents();
        promptDeleteDownloadedArchive();
        m_success = true;
        accept();
    }

    OfficialDataPackage m_package;
    fs::path m_datadir;
    fs::path m_download_dir;
    fs::path m_download_path;
    fs::path m_meta_path;

    QNetworkAccessManager* m_manager{nullptr};
    QNetworkReply* m_probe_reply{nullptr};
    QNetworkReply* m_download_reply{nullptr};
    QFile m_download_output;

    uint64_t m_total_bytes{0};
    uint64_t m_bytes_at_request_start{0};

    QLabel* m_status{nullptr};
    QProgressBar* m_progress{nullptr};
    QLabel* m_progress_percent{nullptr};
    QLabel* m_progress_stats{nullptr};
    QLabel* m_progress_eta{nullptr};
    QTimer* m_progress_timer{nullptr};
    qint64 m_last_progress_ms{0};
    uint64_t m_last_progress_bytes{0};
    double m_smoothed_bytes_per_sec{0};
    bool m_cancelled{false};
    bool m_success{false};
    QString m_last_error;
    uint64_t m_stall_checkpoint_bytes{0};
    qint64 m_stall_checkpoint_ms{0};
};

#include <qt/packagedownloader.moc>

} // namespace

bool PackageDownloader::runBlocking(const OfficialDataPackage& package, const QString& data_dir, QWidget* parent)
{
    ArgsManager preview;
    QString error;
    if (!ReadWizardNetworkSettings(preview, error)) {
        QMessageBox::critical(parent, QApplication::applicationName(), error);
        return false;
    }
    std::error_code ec;
    if (preview.IsArgSet("-blocksdir") || !fs::equivalent(preview.GetDataDirBase(), GUIUtil::QStringToPath(data_dir), ec)) {
        QMessageBox::critical(parent, QApplication::applicationName(), QObject::tr("Select the configured data directory with local block storage before installing a package."));
        return false;
    }
    const fs::path target = preview.GetDataDirNet();
    struct Locks {
        std::vector<fs::path> paths;
        ~Locks() { for (const auto& path : paths) UnlockDirectory(path, ".lock"); }
    } locks;
    for (const auto& path : {target, target / "blocks"}) {
        try {
            fs::create_directories(path);
        } catch (const fs::filesystem_error&) {
            QMessageBox::critical(parent, QApplication::applicationName(), QObject::tr("Cannot create the installation directory."));
            return false;
        }
        if (fs::is_symlink(fs::symlink_status(path)) || util::LockDirectory(path, ".lock") != util::LockResult::Success) {
            QMessageBox::critical(parent, QApplication::applicationName(), QObject::tr("Cannot lock the installation directory. Close any node using it."));
            return false;
        }
        locks.paths.push_back(path);
    }
    PackageDownloadDialog dialog(package, target, preview, parent);
    if (dialog.exec() != QDialog::Accepted || !dialog.succeeded()) {
        const QString detail = dialog.lastError();
        const QString message = detail.isEmpty()
            ? QObject::tr("Failed to install the official data package. You can try again or choose to sync from the network instead.")
            : QObject::tr("Failed to install the official data package:\n\n%1\n\nYou can try again or choose to sync from the network instead.").arg(detail);
        QMessageBox::critical(parent, QApplication::applicationName(), message);
        return false;
    }
    return true;
}
