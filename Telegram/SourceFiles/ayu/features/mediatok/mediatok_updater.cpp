// This is part of MediaTok Desktop — Self-Updater & Update Center.
// This is part of MediaTok Desktop.
#include "ayu/features/mediatok/mediatok_features.h"

#include "apiwrap.h"
#include "api/api_sending.h"
#include "ayu/ayu_settings.h"
#include "ayu/features/mediatok/mediatok_fonts.h"
#include "ayu/features/mediatok/mediatok_langs.h"
#include "ayu/features/mediatok/mediatok_process.h"
#include "ayu/features/mediatok/mediatok_voicemod.h"
#include "ayu/features/mediatok/mediatok_waves.h"
#include "ayu/features/mediatok/mediatok_win_build.h"
#include "ayu/utils/telegram_helpers.h"
#include "base/call_delayed.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_emoji_statuses.h"
#include "data/data_file_origin.h"
#include "data/data_folder.h"
#include "data/data_histories.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_search_controller.h"
#include "data/data_session.h"
#include "data/data_types.h"
#include "data/data_user.h"
#include "data/data_web_page.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/stickers/data_stickers.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "media/media_video_frames.h"
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "styles/style_boxes.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_passcode_box.h"
#include "styles/style_settings.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/image/image.h"
#include "ui/image/image_location_factory.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_adaptive.h"
#include "window/window_session_controller.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QFont>
#include <QtGui/QGuiApplication>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QHostInfo>
#include <QtNetwork/QHttpMultiPart>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>


namespace MediaTok {
namespace {

QNetworkAccessManager &NetworkManager() {
	static QPointer<QNetworkAccessManager> nam;
	if (!nam) {
		nam = new QNetworkAccessManager(QCoreApplication::instance());
	}
	return *nam;
}

} // namespace

namespace {

[[nodiscard]] QString UpdaterConfigPath() {
	return cWorkingDir() + u"tdata/MediaTok_Avatars/updater.json"_q;
}

[[nodiscard]] int ParseWinReleaseNumber(const QString &tag) {
	static const QRegularExpression re(uR"(win-release-(\d+))"_q);
	const auto m = re.match(tag.trimmed());
	if (!m.hasMatch()) {
		return 0;
	}
	bool ok = false;
	const int val = m.captured(1).toInt(&ok);
	return ok ? val : 0;
}

#ifdef Q_OS_WIN
[[nodiscard]] QString EscapePsSingleQuoted(const QString &s) {
	auto copy = s;
	copy.replace(u"'"_q, u"''"_q);
	return copy;
}
#endif

[[nodiscard]] bool IsAllowedUpdaterHost(const QString &rawHost) {
	const auto host = rawHost.trimmed().toLower();
	if (host.isEmpty()) {
		return false;
	}
	if (host == u"github.com"_q
		|| host == u"api.github.com"_q
		|| host == u"mediatok-ota.existentialconflicts.workers.dev"_q
		|| host == u"mediatok-ota.ownermediatok.workers.dev"_q) {
		return true;
	}
	if (host.endsWith(u".githubusercontent.com"_q)
		&& host.size() > QStringLiteral(".githubusercontent.com").size()) {
		return true;
	}
	return false;
}

[[nodiscard]] bool IsAllowedUpdaterUrl(const QUrl &url) {
	if (!url.isValid()
		|| url.scheme().toLower() != u"https"_q
		|| !url.userInfo().isEmpty()) {
		return false;
	}
	return IsAllowedUpdaterHost(url.host());
}

[[nodiscard]] QString NormalizeSha256Hex(const QString &raw) {
	auto s = raw.trimmed();
	if (s.startsWith(u"sha256:"_q, Qt::CaseInsensitive)) {
		s = s.mid(7).trimmed();
	}
	static const QRegularExpression kHex64Re(u"^[0-9a-fA-F]{64}$"_q);
	return kHex64Re.match(s).hasMatch() ? s.toLower() : QString();
}

struct ParsedWindowsRelease {
	QString tag;
	QString downloadUrl;
	QString expectedSha;
	int build = 0;
	qint64 sizeBytes = 0;
};

[[nodiscard]] int ParseJsonIntFlexible(const QJsonValue &v) {
	if (v.isDouble()) {
		return v.toInt(0);
	}
	if (v.isString()) {
		bool ok = false;
		const int n = v.toString().trimmed().toInt(&ok);
		return ok ? n : 0;
	}
	return 0;
}

[[nodiscard]] std::optional<ParsedWindowsRelease> ParseWindowsReleasePayload(
		const QJsonObject &rootObj) {
	const QJsonObject obj = rootObj.value(u"windows"_q).isObject()
		? rootObj.value(u"windows"_q).toObject()
		: rootObj;

	QString tag = obj.value(u"tag_name"_q).toString().trimmed();
	if (tag.isEmpty()) {
		tag = obj.value(u"tag"_q).toString().trimmed();
	}
	if (tag.isEmpty()) {
		tag = obj.value(u"version"_q).toString().trimmed();
	}

	int remoteBuild = ParseWinReleaseNumber(tag);
	if (remoteBuild <= 0) {
		remoteBuild = ParseJsonIntFlexible(obj.value(u"build"_q));
	}
	if (remoteBuild <= 0) {
		remoteBuild = ParseJsonIntFlexible(obj.value(u"build_number"_q));
	}
	if (remoteBuild <= 0) {
		remoteBuild = ParseJsonIntFlexible(obj.value(u"buildNumber"_q));
	}
	if (remoteBuild <= 0 && !tag.isEmpty()) {
		bool ok = false;
		const int directNum = tag.toInt(&ok);
		if (ok && directNum > 0) {
			remoteBuild = directNum;
		}
	}
	if (tag.isEmpty() && remoteBuild > 0) {
		tag = u"win-release-%1"_q.arg(remoteBuild);
	}

	QString preferredUrl;
	QString preferredSha;
	qint64 preferredSize = 0;

	QString fallbackUrl;
	QString fallbackSha;
	qint64 fallbackSize = 0;

	const auto assets = obj.value(u"assets"_q).toArray();
	for (const auto &v : assets) {
		const auto a = v.toObject();
		const auto name = a.value(u"name"_q).toString().trimmed();
		if (!name.endsWith(u".zip"_q, Qt::CaseInsensitive)) {
			continue;
		}
		auto url = a.value(u"browser_download_url"_q).toString().trimmed();
		if (url.isEmpty()) {
			url = a.value(u"download_url"_q).toString().trimmed();
		}
		if (url.isEmpty()) {
			url = a.value(u"url"_q).toString().trimmed();
		}
		if (!IsAllowedUpdaterUrl(QUrl(url))) {
			continue;
		}
		const auto sz = static_cast<qint64>(a.value(u"size"_q).toDouble(0.0));
		auto sha = NormalizeSha256Hex(a.value(u"digest"_q).toString());
		if (sha.isEmpty()) {
			sha = NormalizeSha256Hex(a.value(u"sha256"_q).toString());
		}
		if (name.contains(u"win64"_q, Qt::CaseInsensitive)) {
			preferredUrl = url;
			preferredSha = sha;
			preferredSize = sz;
			break;
		}
		if (fallbackUrl.isEmpty()) {
			fallbackUrl = url;
			fallbackSha = sha;
			fallbackSize = sz;
		}
	}

	ParsedWindowsRelease out;
	out.tag = tag;
	out.build = remoteBuild;
	if (!preferredUrl.isEmpty()) {
		out.downloadUrl = preferredUrl;
		out.expectedSha = preferredSha;
		out.sizeBytes = preferredSize;
	} else if (!fallbackUrl.isEmpty()) {
		out.downloadUrl = fallbackUrl;
		out.expectedSha = fallbackSha;
		out.sizeBytes = fallbackSize;
	} else {
		for (const auto key : {
			u"download_url"_q,
			u"downloadUrl"_q,
			u"browser_download_url"_q,
			u"url"_q,
		}) {
			const auto candidate = obj.value(key).toString().trimmed();
			if (!candidate.isEmpty() && IsAllowedUpdaterUrl(QUrl(candidate))) {
				out.downloadUrl = candidate;
				break;
			}
		}
		out.expectedSha = NormalizeSha256Hex(obj.value(u"sha256"_q).toString());
		if (out.expectedSha.isEmpty()) {
			out.expectedSha = NormalizeSha256Hex(obj.value(u"digest"_q).toString());
		}
		out.sizeBytes = static_cast<qint64>(obj.value(u"size"_q).toDouble(
			obj.value(u"size_bytes"_q).toDouble(
				obj.value(u"sizeBytes"_q).toDouble(0.0))));
	}

	if (out.build <= 0 && out.tag.isEmpty() && out.downloadUrl.isEmpty()) {
		return std::nullopt;
	}
	return out;
}

void FetchLatestWindowsRelease(
		int localBuild,
		Fn<void(std::optional<ParsedWindowsRelease>, QString)> done) {
	const auto requestEndpoint = [localBuild](
			const QUrl &endpoint,
			const QByteArray &acceptHeader,
			Fn<void(int status, QNetworkReply::NetworkError err, QString errText, QByteArray body)> callback) {
		QNetworkRequest req(endpoint);
		req.setAttribute(
			QNetworkRequest::RedirectPolicyAttribute,
			QNetworkRequest::NoLessSafeRedirectPolicy);
		req.setHeader(
			QNetworkRequest::UserAgentHeader,
			u"MediaTokDesktop/%1"_q.arg(localBuild));
		req.setRawHeader("Accept", acceptHeader);
		req.setTransferTimeout(15000);

		QPointer<QNetworkReply> reply = NetworkManager().get(req);
		auto blockedRedirect = std::make_shared<bool>(false);
		QObject::connect(
			reply,
			&QNetworkReply::redirected,
			reply,
			[reply, blockedRedirect](const QUrl &target) {
				if (!reply) {
					return;
				}
				if (!IsAllowedUpdaterUrl(reply->url().resolved(target))) {
					*blockedRedirect = true;
					reply->abort();
				}
			});
		QObject::connect(
			reply,
			&QNetworkReply::finished,
			[reply, blockedRedirect, callback = std::move(callback)] {
				if (!reply) {
					return;
				}
				const int status = reply->attribute(
					QNetworkRequest::HttpStatusCodeAttribute).toInt();
				const auto err = (*blockedRedirect || !IsAllowedUpdaterUrl(reply->url()))
					? QNetworkReply::ContentAccessDenied
					: reply->error();
				const auto errText = *blockedRedirect
					? u"Недоверенный редирект"_q
					: reply->errorString();
				const auto bytes = reply->readAll();
				callback(status, err, errText, bytes);
			});
		QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
	};

	const QUrl githubUrl(
		u"https://api.github.com/repos/existentialconflicts/MediaTok-Windows/releases/latest"_q);
	const QUrl otaFallbackUrl(
		u"https://mediatok-ota.existentialconflicts.workers.dev/windows/latest.json"_q);

	requestEndpoint(
		githubUrl,
		QByteArrayLiteral("application/vnd.github+json"),
		[requestEndpoint, otaFallbackUrl, done = std::move(done)](
				int ghStatus,
				QNetworkReply::NetworkError ghErr,
				QString ghErrText,
				QByteArray ghBytes) mutable {
			if (ghErr == QNetworkReply::NoError && ghStatus >= 200 && ghStatus < 300) {
				const auto doc = QJsonDocument::fromJson(ghBytes);
				if (doc.isObject()) {
					if (auto parsed = ParseWindowsReleasePayload(doc.object())) {
						done(std::move(parsed), QString());
						return;
					}
				}
			}

			// Fallback to MediaTok OTA Worker when GitHub API returns 403/5xx or fails.
			requestEndpoint(
				otaFallbackUrl,
				QByteArrayLiteral("application/json"),
				[ghErrText, done = std::move(done)](
						int otaStatus,
						QNetworkReply::NetworkError otaErr,
						QString otaErrText,
						QByteArray otaBytes) {
					if (otaErr == QNetworkReply::NoError
						&& otaStatus >= 200
						&& otaStatus < 300) {
						const auto doc = QJsonDocument::fromJson(otaBytes);
						if (doc.isObject()) {
							if (auto parsed = ParseWindowsReleasePayload(doc.object())) {
								done(std::move(parsed), QString());
								return;
							}
						}
					}
					done(
						std::nullopt,
						!otaErrText.isEmpty() ? otaErrText : ghErrText);
				});
		});
}

void StartWindowsSelfUpdateDownload(
		not_null<Window::SessionController*> controller,
		const QString &tag,
		const QString &downloadUrl,
		const QString &expectedSha256Hex) {
	const QUrl parsedDownloadUrl(downloadUrl.trimmed());
	if (!IsAllowedUpdaterUrl(parsedDownloadUrl)) {
		controller->showToast(u"MediaTok: заблокирован недоверенный хост обновления"_q);
		return;
	}

	static bool downloading = false;
	if (downloading) {
		controller->showToast(u"MediaTok: загрузка обновления уже идёт..."_q);
		return;
	}
	downloading = true;

	QString safeTag = tag.trimmed();
	safeTag.replace(QRegularExpression(u"[^A-Za-z0-9._-]"_q), u"_"_q);
	if (safeTag.isEmpty()) {
		safeTag = u"mediatok_latest"_q;
	}

	const auto weak = base::make_weak(controller);
	const auto tempBase = QDir(
		QStandardPaths::writableLocation(QStandardPaths::TempLocation))
		.filePath(u"MediaTok_Update"_q);
	QDir().mkpath(tempBase);
	const auto zipPath = QDir(tempBase).filePath(safeTag + u".zip"_q);
	QFile::remove(zipPath);

	auto file = std::make_shared<QFile>(zipPath);
	if (!file->open(QIODevice::WriteOnly)) {
		downloading = false;
		controller->showToast(u"MediaTok: не удалось создать временный файл обновления"_q);
		return;
	}
	auto hasher = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
	auto lastPctBucket = std::make_shared<int>(0);
	auto blockedRedirect = std::make_shared<bool>(false);

	controller->showToast(u"MediaTok: скачиваю обновление %1..."_q.arg(tag));

	QNetworkRequest req(parsedDownloadUrl);
	req.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	req.setHeader(
		QNetworkRequest::UserAgentHeader,
		u"MediaTokDesktop/%1"_q.arg(CurrentWindowsBuildNumber()));

	QPointer<QNetworkReply> reply = NetworkManager().get(req);
	auto timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(300000);
	QObject::connect(timer, &QTimer::timeout, reply, [=] {
		if (reply) {
			reply->abort();
		}
	});
	timer->start();

	QObject::connect(
		reply,
		&QNetworkReply::redirected,
		reply,
		[reply, blockedRedirect](const QUrl &target) {
			if (!reply) {
				return;
			}
			if (!IsAllowedUpdaterUrl(reply->url().resolved(target))) {
				*blockedRedirect = true;
				reply->abort();
			}
		});

	QObject::connect(reply, &QNetworkReply::readyRead, [=] {
		if (!reply || !file->isOpen() || *blockedRedirect) {
			return;
		}
		if (!IsAllowedUpdaterUrl(reply->url())) {
			*blockedRedirect = true;
			reply->abort();
			return;
		}
		const auto chunk = reply->readAll();
		if (!chunk.isEmpty()) {
			file->write(chunk);
			hasher->addData(chunk);
		}
	});

	QObject::connect(
		reply,
		&QNetworkReply::downloadProgress,
		[=](qint64 received, qint64 total) {
			if (total <= 0) {
				return;
			}
			const int pct = int((received * 100) / total);
			const int bucket = (pct / 25) * 25;
			if (bucket >= 25 && bucket < 100 && bucket > *lastPctBucket) {
				*lastPctBucket = bucket;
				if (const auto strong = weak.get()) {
					strong->showToast(
						u"MediaTok: загрузка %1 — %2%"_q.arg(tag).arg(bucket));
				}
			}
		});

	QObject::connect(reply, &QNetworkReply::finished, [=] {
		downloading = false;
		if (!reply) {
			file->close();
			QFile::remove(zipPath);
			return;
		}
		const auto tail = (*blockedRedirect || !IsAllowedUpdaterUrl(reply->url()))
			? QByteArray()
			: reply->readAll();
		if (!tail.isEmpty() && file->isOpen()) {
			file->write(tail);
			hasher->addData(tail);
		}
		file->flush();
		file->close();
		const bool untrustedFinal = *blockedRedirect || !IsAllowedUpdaterUrl(reply->url());
		const auto err = untrustedFinal
			? QNetworkReply::ContentAccessDenied
			: reply->error();
		const auto errText = untrustedFinal
			? u"недоверенный хост редиректа"_q
			: reply->errorString();
		reply->deleteLater();

		const auto strong = weak.get();
		if (err != QNetworkReply::NoError) {
			QFile::remove(zipPath);
			if (strong) {
				strong->showToast(u"MediaTok: ошибка скачивания — %1"_q.arg(errText));
			}
			return;
		}

		QFile checkFile(zipPath);
		const qint64 fileSize = checkFile.size();
		QByteArray magic;
		if (checkFile.open(QIODevice::ReadOnly)) {
			magic = checkFile.read(4);
			checkFile.close();
		}
		if (fileSize < 10 * 1024 * 1024
			|| magic.size() < 4
			|| magic[0] != 'P'
			|| magic[1] != 'K') {
			QFile::remove(zipPath);
			if (strong) {
				strong->showToast(u"MediaTok: повреждённый архив обновления"_q);
			}
			return;
		}

		if (!expectedSha256Hex.isEmpty()) {
			const auto actualHex = QString::fromLatin1(
				hasher->result().toHex()).toLower();
			if (actualHex != expectedSha256Hex.toLower()) {
				QFile::remove(zipPath);
				if (strong) {
					strong->showToast(u"MediaTok: SHA-256 архива не совпал, обновление отменено"_q);
				}
				return;
			}
		}

#ifdef Q_OS_WIN
		const auto currentExe = QDir::toNativeSeparators(
			QCoreApplication::applicationFilePath());
		const auto appDir = QDir::toNativeSeparators(
			QCoreApplication::applicationDirPath());
		const auto nativeZip = QDir::toNativeSeparators(zipPath);
		const auto extractDir = QDir::toNativeSeparators(
			QDir(tempBase).filePath(u"extracted_"_q + safeTag));
		const auto scriptPath = QDir::toNativeSeparators(
			QDir(tempBase).filePath(u"apply_update.ps1"_q));
		const qint64 pid = QCoreApplication::applicationPid();

		const QString psScript = QStringLiteral(
			"$ErrorActionPreference = 'Stop'\n"
			"$pidToWait = %1\n"
			"$zipPath = '%2'\n"
			"$extractDir = '%3'\n"
			"$targetExe = '%4'\n"
			"$appDir = '%5'\n"
			"for ($i = 0; $i -lt 60; $i++) {\n"
			"  if (-not (Get-Process -Id $pidToWait -ErrorAction SilentlyContinue)) { break }\n"
			"  Start-Sleep -Milliseconds 500\n"
			"}\n"
			"if (Test-Path -LiteralPath $extractDir) { Remove-Item -LiteralPath $extractDir -Recurse -Force }\n"
			"Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir -Force\n"
			"$newExe = Get-ChildItem -LiteralPath $extractDir -Recurse -Filter 'MediaTok.exe' | Select-Object -First 1\n"
			"if (-not $newExe) { $newExe = Get-ChildItem -LiteralPath $extractDir -Recurse -Filter 'Telegram.exe' | Select-Object -First 1 }\n"
			"if (-not $newExe -or $newExe.Length -lt 20MB) { exit 2 }\n"
			"$bakExe = $targetExe + '.old'\n"
			"$installed = $false\n"
			"for ($r = 0; $r -lt 15; $r++) {\n"
			"  try {\n"
			"    if ((Test-Path -LiteralPath $targetExe) -and (Test-Path -LiteralPath $bakExe)) { Remove-Item -LiteralPath $bakExe -Force -ErrorAction SilentlyContinue }\n"
			"    if (Test-Path -LiteralPath $targetExe) { Move-Item -LiteralPath $targetExe -Destination $bakExe -Force }\n"
			"    Copy-Item -LiteralPath $newExe.FullName -Destination $targetExe -Force\n"
			"    if (Test-Path -LiteralPath $targetExe) { $installed = $true; break }\n"
			"  } catch {\n"
			"    Start-Sleep -Milliseconds 500\n"
			"  }\n"
			"}\n"
			"if ((-not $installed) -and (-not (Test-Path -LiteralPath $targetExe)) -and (Test-Path -LiteralPath $bakExe)) {\n"
			"  Move-Item -LiteralPath $bakExe -Destination $targetExe -Force -ErrorAction SilentlyContinue\n"
			"}\n"
			"$newUpdater = Get-ChildItem -LiteralPath $extractDir -Recurse -Filter 'Updater.exe' | Select-Object -First 1\n"
			"if ($installed -and $newUpdater) { Copy-Item -LiteralPath $newUpdater.FullName -Destination (Join-Path $appDir 'Updater.exe') -Force -ErrorAction SilentlyContinue }\n"
			"if (Test-Path -LiteralPath $targetExe) { Start-Process -FilePath $targetExe -WorkingDirectory $appDir }\n"
			"Start-Sleep -Seconds 2\n"
			"if ($installed -and (Test-Path -LiteralPath $targetExe)) { Remove-Item -LiteralPath $bakExe -Force -ErrorAction SilentlyContinue }\n"
			"Remove-Item -LiteralPath $zipPath -Force -ErrorAction SilentlyContinue\n"
			"Remove-Item -LiteralPath $extractDir -Recurse -Force -ErrorAction SilentlyContinue\n")
			.arg(pid)
			.arg(EscapePsSingleQuoted(nativeZip))
			.arg(EscapePsSingleQuoted(extractDir))
			.arg(EscapePsSingleQuoted(currentExe))
			.arg(EscapePsSingleQuoted(appDir));

		QFile sf(scriptPath);
		if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			if (strong) {
				strong->showToast(u"MediaTok: не удалось записать скрипт установки"_q);
			}
			return;
		}
		sf.write("\xEF\xBB\xBF", 3);
		sf.write(psScript.toUtf8());
		sf.close();

		const bool launched = StartDetachedHiddenProcess(
			u"powershell.exe"_q,
			{
				u"-NoProfile"_q,
				u"-ExecutionPolicy"_q,
				u"Bypass"_q,
				u"-WindowStyle"_q,
				u"Hidden"_q,
				u"-File"_q,
				scriptPath,
			},
			tempBase);
		if (!launched) {
			if (strong) {
				strong->showToast(u"MediaTok: не удалось запустить установщик обновления"_q);
			}
			return;
		}
		if (strong) {
			strong->showToast(u"MediaTok: %1 проверен (SHA-256 OK), перезапускаюсь..."_q.arg(tag));
		}
		QTimer::singleShot(700, QCoreApplication::instance(), [] {
			Core::Quit();
		});
#else
		if (strong) {
			strong->showToast(u"MediaTok: обновление скачано в %1"_q.arg(zipPath));
		}
#endif
	});
}

} // namespace

int CurrentWindowsBuildNumber() {
	return MEDIATOK_WIN_BUILD_NUMBER;
}

bool AutoUpdateEnabled() {
	QFile f(UpdaterConfigPath());
	if (!f.open(QIODevice::ReadOnly)) {
		return true;
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isObject()) {
		return true;
	}
	const auto obj = doc.object();
	return obj.contains(u"autoUpdate"_q)
		? obj.value(u"autoUpdate"_q).toBool(true)
		: true;
}

bool SilentAutoUpdateEnabled() {
	QFile f(UpdaterConfigPath());
	if (!f.open(QIODevice::ReadOnly)) {
		return true;
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isObject()) {
		return true;
	}
	const auto obj = doc.object();
	return obj.contains(u"silentAutoUpdate"_q)
		? obj.value(u"silentAutoUpdate"_q).toBool(true)
		: true;
}

void SetAutoUpdateEnabled(bool enabled) {
	const auto path = UpdaterConfigPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QJsonObject obj;
	{
		QFile rf(path);
		if (rf.open(QIODevice::ReadOnly)) {
			const auto doc = QJsonDocument::fromJson(rf.readAll());
			if (doc.isObject()) {
				obj = doc.object();
			}
		}
	}
	obj.insert(u"autoUpdate"_q, enabled);
	QSaveFile f(path);
	if (f.open(QIODevice::WriteOnly)) {
		f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
		f.commit();
	}
}

void SetSilentAutoUpdateEnabled(bool enabled) {
	const auto path = UpdaterConfigPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QJsonObject obj;
	{
		QFile rf(path);
		if (rf.open(QIODevice::ReadOnly)) {
			const auto doc = QJsonDocument::fromJson(rf.readAll());
			if (doc.isObject()) {
				obj = doc.object();
			}
		}
	}
	obj.insert(u"silentAutoUpdate"_q, enabled);
	QSaveFile f(path);
	if (f.open(QIODevice::WriteOnly)) {
		f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
		f.commit();
	}
}

void ScheduleStartupUpdateCheck(
		not_null<Window::SessionController*> controller) {
	static bool scheduled = false;
	if (scheduled || !AutoUpdateEnabled()) {
		return;
	}
	scheduled = true;
	CheckForUpdates(controller, true);
}

void CheckForUpdates(
		not_null<Window::SessionController*> controller,
		bool silentIfUpToDate) {
	static bool checking = false;
	if (checking) {
		if (!silentIfUpToDate) {
			controller->showToast(u"MediaTok: уже проверяю обновления..."_q);
		}
		return;
	}
	checking = true;
	if (!silentIfUpToDate) {
		controller->showToast(u"MediaTok: проверяю свежий релиз..."_q);
	}

	const auto weak = base::make_weak(controller);
	const int localBuild = CurrentWindowsBuildNumber();
	FetchLatestWindowsRelease(
		localBuild,
		[weak, localBuild, silentIfUpToDate](
				std::optional<ParsedWindowsRelease> parsed,
				QString errorText) {
			checking = false;
			const auto strong = weak.get();
			if (!strong) {
				return;
			}
			if (!parsed) {
				if (!silentIfUpToDate) {
					strong->showToast(
						errorText.isEmpty()
							? u"MediaTok: не удалось проверить обновления"_q
							: u"MediaTok: не удалось проверить обновления (%1)"_q.arg(errorText));
				}
				return;
			}

			const auto tag = parsed->tag;
			const int remoteBuild = parsed->build;
			const auto downloadUrl = parsed->downloadUrl;
			const auto expectedSha = parsed->expectedSha;
			const qint64 sizeBytes = parsed->sizeBytes;

			if (remoteBuild <= localBuild || downloadUrl.isEmpty()) {
				if (!silentIfUpToDate) {
					strong->showToast(
						u"MediaTok Windows: у вас актуальная сборка (win-release-%1)"_q
							.arg(localBuild));
				}
				return;
			}

			if (silentIfUpToDate && SilentAutoUpdateEnabled()) {
				strong->showToast(
					u"MediaTok: найдена новая сборка %1 — обновляю автоматически..."_q
						.arg(tag));
				StartWindowsSelfUpdateDownload(strong, tag, downloadUrl, expectedSha);
				return;
			}

			const auto sizeMb = sizeBytes > 0
				? QString::number(double(sizeBytes) / (1024.0 * 1024.0), 'f', 1) + u" МБ"_q
				: u"~85 МБ"_q;
			const auto prompt = u"Доступно обновление MediaTok Windows!\n\n"
				"Текущая сборка: win-release-%1\n"
				"Новая сборка: %2 (%3)\n\n"
				"Скачать архив, проверить SHA-256 и автоматически заменить MediaTok.exe? "
				"Все чаты и tdata останутся нетронутыми."_q
				.arg(localBuild)
				.arg(tag, sizeMb);

			strong->show(Ui::MakeConfirmBox({
				.text = prompt,
				.confirmed = [=](Fn<void()> close) {
					close();
					if (const auto s = weak.get()) {
						StartWindowsSelfUpdateDownload(s, tag, downloadUrl, expectedSha);
					}
				},
				.confirmText = u"Обновить"_q,
				.cancelText = u"Позже"_q,
			}));
		});
}

void ShowUpdateCenterBox(not_null<Window::SessionController*> controller) {
	const auto weak = base::make_weak(controller);
	const int localBuild = CurrentWindowsBuildNumber();

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Обновление MediaTok"_q));
		box->setWidth(st::boxWideWidth);

		auto statusVar = std::make_shared<rpl::variable<QString>>(
			u"Текущая сборка: #%1\nПроверяем наличие обновлений…"_q.arg(localBuild));
		auto notesVar = std::make_shared<rpl::variable<QString>>(
			u"Что нового:\n"
			"• Автоматические обновления в один клик (GitHub + MediaTok OTA)\n"
			"• Нативный тёмный кошелёк Tonkeeper 1:1\n"
			"• Скорость воспроизведения 0.2x – 8x со звуком\n"
			"• Анти-Казино щит, фильтр слов, Lockdown вайтлист и встроенные прокси"_q);

		auto remote = std::make_shared<ParsedWindowsRelease>();
		const auto boxGuard = QPointer<Ui::GenericBox>(box.get());

		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			statusVar->value(),
			st::boxLabel));

		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			notesVar->value(),
			st::boxDividerLabel));

		const auto autoChk = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			u"Проверять обновления при запуске"_q,
			AutoUpdateEnabled(),
			st::defaultBoxCheckbox));
		autoChk->checkedChanges(
		) | rpl::on_next([](bool checked) {
			SetAutoUpdateEnabled(checked);
		}, autoChk->lifetime());

		const auto silentChk = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			u"Устанавливать автоматически без запроса"_q,
			SilentAutoUpdateEnabled(),
			st::defaultBoxCheckbox));
		silentChk->checkedChanges(
		) | rpl::on_next([](bool checked) {
			SetSilentAutoUpdateEnabled(checked);
		}, silentChk->lifetime());

		box->addButton(rpl::single(u"Обновить"_q), [=] {
			const auto strong = weak.get();
			if (!strong) {
				return;
			}
			if (remote->build > localBuild && !remote->downloadUrl.isEmpty()) {
				box->closeBox();
				StartWindowsSelfUpdateDownload(
					strong,
					remote->tag,
					remote->downloadUrl,
					remote->expectedSha);
			} else {
				CheckForUpdates(strong, false);
			}
		});
		box->addLeftButton(rpl::single(u"Закрыть"_q), [=] { box->closeBox(); });

		FetchLatestWindowsRelease(
			localBuild,
			[boxGuard, statusVar, remote, localBuild](
					std::optional<ParsedWindowsRelease> parsed,
					QString) {
				if (!boxGuard) {
					return;
				}
				if (!parsed) {
					*statusVar = u"Текущая сборка: #%1\nНе удалось связаться с сервером обновлений."_q.arg(localBuild);
					return;
				}
				*remote = *parsed;
				if (remote->build > localBuild && !remote->downloadUrl.isEmpty()) {
					const auto mb = remote->sizeBytes > 0
						? QString::number(double(remote->sizeBytes) / (1024.0 * 1024.0), 'f', 1) + u" МБ"_q
						: u"~85 МБ"_q;
					*statusVar = u"Доступно обновление: #%1 → #%2 (%3)\nНажмите «Обновить» — установка пройдёт автоматически."_q
						.arg(localBuild).arg(remote->build).arg(mb);
				} else {
					*statusVar = u"Установлена актуальная версия (#%1).\nНовых обновлений пока нет."_q.arg(localBuild);
				}
			});
	}));
}

} // namespace MediaTok
