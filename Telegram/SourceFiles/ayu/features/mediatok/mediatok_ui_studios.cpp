// This is part of MediaTok Desktop — Checkmarks, Section Icons, Auto-Delete & Shadow Ignore Studios.
// This is part of MediaTok Desktop.
#include "ayu/features/mediatok/mediatok_features.h"
#include "ayu/features/mediatok/mediatok_past_parity.h"

#include "apiwrap.h"
#include "api/api_sending.h"
#include "ayu/ayu_settings.h"
#include "ayu/features/mediatok/mediatok_fonts.h"
#include "ayu/features/mediatok/mediatok_langs.h"
#include "ayu/features/mediatok/mediatok_process.h"
#include "ayu/features/mediatok/mediatok_voicemod.h"
#include "ayu/features/mediatok/mediatok_wave26_27.h"
#include "ayu/features/mediatok/mediatok_waves.h"
#include "ayu/features/mediatok/mediatok_win_build.h"
#include "ayu/utils/telegram_helpers.h"
#include "base/call_delayed.h"
#include "base/event_filter.h"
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
#include "main/main_account.h"
#include "main/main_domain.h"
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
#include "window/themes/window_theme.h"
#include "window/window_adaptive.h"
#include "window/window_controller.h"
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
#include <QtWidgets/QColorDialog>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>


namespace MediaTok {
namespace {

[[nodiscard]] QString RealMainUsername(not_null<const PeerData*> peer) {
	if (const auto user = peer->asUser()) {
		return user->username();
	} else if (const auto channel = peer->asChannel()) {
		return channel->username();
	}
	return QString();
}

} // namespace

namespace {

bool WriteJsonAtomic(const QString &path, const QJsonObject &obj) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile sf(path);
	if (!sf.open(QIODevice::WriteOnly)) {
		return false;
	}
	const auto data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
	if (sf.write(data) != data.size()) {
		sf.cancelWriting();
		return false;
	}
	return sf.commit();
}

QJsonObject ReadJsonObject(const QString &path) {
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) {
		return {};
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	return doc.isObject() ? doc.object() : QJsonObject();
}

bool SaveNormalizedPngAtomic(
		const QString &srcPath,
		const QString &dstPath,
		int targetSide,
		bool centerCrop,
		QString *errorOut = nullptr) {
	QImageReader reader(srcPath);
	reader.setAutoTransform(true);
	QImage src = reader.read();
	if (src.isNull() || src.width() <= 0 || src.height() <= 0) {
		if (errorOut) {
			*errorOut = u"Не удалось прочитать изображение (проверьте PNG/JPG)"_q;
		}
		return false;
	}

	QImage canvas(targetSide, targetSide, QImage::Format_ARGB32_Premultiplied);
	canvas.fill(Qt::transparent);
	{
		QPainter p(&canvas);
		p.setRenderHints(
			QPainter::Antialiasing | QPainter::SmoothPixmapTransform,
			true);
		const double sw = double(src.width());
		const double sh = double(src.height());
		if (centerCrop) {
			const double side = std::min(sw, sh);
			const QRectF srcRect(
				(sw - side) * 0.5,
				(sh - side) * 0.5,
				side,
				side);
			p.drawImage(
				QRectF(0.0, 0.0, double(targetSide), double(targetSide)),
				src,
				srcRect);
		} else {
			const double scale = std::min(double(targetSide) / sw, double(targetSide) / sh);
			const double dw = sw * scale;
			const double dh = sh * scale;
			p.drawImage(
				QRectF(
					(double(targetSide) - dw) * 0.5,
					(double(targetSide) - dh) * 0.5,
					dw,
					dh),
				src);
		}
	}

	QDir().mkpath(QFileInfo(dstPath).absolutePath());
	QSaveFile sf(dstPath);
	if (!sf.open(QIODevice::WriteOnly)) {
		if (errorOut) {
			*errorOut = u"Не удалось открыть файл для записи PNG"_q;
		}
		return false;
	}
	if (!canvas.save(&sf, "PNG") || !sf.commit()) {
		sf.cancelWriting();
		if (errorOut) {
			*errorOut = u"Не удалось сохранить PNG на диск"_q;
		}
		return false;
	}
	return true;
}

void RepaintAllTopLevelWidgets() {
	for (auto *widget : QApplication::topLevelWidgets()) {
		if (widget && widget->isVisible()) {
			widget->update();
			for (auto *child : widget->findChildren<QWidget*>()) {
				if (child && child->isVisible()) {
					child->update();
				}
			}
		}
	}
}

[[nodiscard]] QString CheckmarksDirPath() {
	return cWorkingDir() + u"tdata/MediaTok_Avatars/checkmarks"_q;
}

[[nodiscard]] QString CheckmarksConfigPath() {
	return CheckmarksDirPath() + u"/config.json"_q;
}

[[nodiscard]] QString CheckmarkPngPath(bool isRead) {
	return CheckmarksDirPath() + (isRead ? u"/read.png"_q : u"/delivered.png"_q);
}

struct CheckmarkCacheState {
	bool loaded = false;
	int mode = 0; // 0 = classic, 1 = minimal dot, 2 = custom_png, 3 = unicode/emoji, 4 = telegram custom emoji
	QImage deliveredImg;
	QImage readImg;
	QString deliveredEmoji = u"○"_q;
	QString readEmoji = u"●"_q;
	QString deliveredHex;
	QString readHex;
	DocumentId deliveredDocId = 0;
	DocumentId readDocId = 0;
};

CheckmarkCacheState &CheckmarksCache() {
	static CheckmarkCacheState state;
	return state;
}

[[nodiscard]] std::optional<QColor> ParseHexColorString(const QString &raw) {
	auto s = raw.trimmed();
	if (s.isEmpty()) {
		return std::nullopt;
	}
	if (!s.startsWith('#')) {
		s.prepend('#');
	}
	static const QRegularExpression kHexRe(u"^#(?:[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"_q);
	if (!kHexRe.match(s).hasMatch()) {
		return std::nullopt;
	}
	QColor c(s);
	return c.isValid() ? std::make_optional(c) : std::nullopt;
}

[[nodiscard]] QColor EnsureContrastForTheme(const QColor &raw, const QColor &fallback) {
	if (!raw.isValid()) {
		return fallback;
	}
	const QColor bg = st::windowBg->c;
	const bool darkTheme = (bg.red() * 299 + bg.green() * 587 + bg.blue() * 114) < 128000;
	const int lum = (raw.red() * 299 + raw.green() * 587 + raw.blue() * 114) / 1000;
	if (darkTheme && lum < 55) {
		return raw.lighter(210);
	}
	if (!darkTheme && lum > 205) {
		return raw.darker(190);
	}
	return raw;
}

void ReloadCheckmarksCache() {
	auto &s = CheckmarksCache();
	s.loaded = true;
	const auto obj = ReadJsonObject(CheckmarksConfigPath());
	const auto modeStr = obj.value(u"mode"_q).toString(u"default"_q);
	if (modeStr == u"minimal"_q) {
		s.mode = 1;
	} else if (modeStr == u"custom_png"_q) {
		s.mode = 2;
	} else if (modeStr == u"emoji"_q) {
		s.mode = 3;
	} else if (modeStr == u"custom_emoji"_q) {
		s.mode = 4;
	} else {
		s.mode = 0;
	}
	const auto dEmoji = obj.value(u"delivered_emoji"_q).toString().trimmed();
	const auto rEmoji = obj.value(u"read_emoji"_q).toString().trimmed();
	s.deliveredEmoji = dEmoji.isEmpty() ? u"○"_q : dEmoji;
	s.readEmoji = rEmoji.isEmpty() ? u"●"_q : rEmoji;
	s.deliveredHex = obj.value(u"delivered_hex"_q).toString().trimmed();
	s.readHex = obj.value(u"read_hex"_q).toString().trimmed();
	bool okD = false;
	bool okR = false;
	const uint64 dDoc = obj.value(u"delivered_doc_id"_q).toString().toULongLong(&okD);
	const uint64 rDoc = obj.value(u"read_doc_id"_q).toString().toULongLong(&okR);
	s.deliveredDocId = (okD && dDoc != 0) ? DocumentId(dDoc) : DocumentId(0);
	s.readDocId = (okR && rDoc != 0) ? DocumentId(rDoc) : DocumentId(0);
	auto loadImg = [](const QString &path) -> QImage {
		if (!QFileInfo::exists(path)) {
			return {};
		}
		QImage img(path);
		return img.isNull()
			? QImage()
			: img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	};
	s.deliveredImg = loadImg(CheckmarkPngPath(false));
	s.readImg = loadImg(CheckmarkPngPath(true));
}

void EnsureCheckmarksLoaded() {
	if (!CheckmarksCache().loaded) {
		ReloadCheckmarksCache();
	}
}

void PersistCheckmarksState() {
	EnsureCheckmarksLoaded();
	const auto &s = CheckmarksCache();
	QJsonObject obj;
	obj.insert(
		u"mode"_q,
		s.mode == 1 ? u"minimal"_q
		: s.mode == 2 ? u"custom_png"_q
		: s.mode == 3 ? u"emoji"_q
		: s.mode == 4 ? u"custom_emoji"_q
		: u"default"_q);
	obj.insert(u"delivered_emoji"_q, s.deliveredEmoji);
	obj.insert(u"read_emoji"_q, s.readEmoji);
	obj.insert(u"delivered_hex"_q, s.deliveredHex);
	obj.insert(u"read_hex"_q, s.readHex);
	obj.insert(u"delivered_doc_id"_q, QString::number(uint64(s.deliveredDocId)));
	obj.insert(u"read_doc_id"_q, QString::number(uint64(s.readDocId)));
	WriteJsonAtomic(CheckmarksConfigPath(), obj);
	RepaintAllTopLevelWidgets();
}

void SaveCheckmarksConfig(int mode, const QString &deliveredEmoji, const QString &readEmoji) {
	EnsureCheckmarksLoaded();
	const int clamped = std::clamp(mode, 0, 4);
	auto &s = CheckmarksCache();
	s.mode = clamped;
	auto safeTruncate = [](const QString &raw, int maxUnits) -> QString {
		QString str = raw.trimmed();
		if (str.size() <= maxUnits) {
			return str;
		}
		int cut = maxUnits;
		if (cut > 0 && str.at(cut - 1).isHighSurrogate()) {
			--cut;
		}
		return str.left(cut);
	};
	if (!deliveredEmoji.trimmed().isEmpty()) {
		s.deliveredEmoji = safeTruncate(deliveredEmoji, 8);
	}
	if (!readEmoji.trimmed().isEmpty()) {
		s.readEmoji = safeTruncate(readEmoji, 8);
	}
	PersistCheckmarksState();
}

void SaveCheckmarksMode(int mode) {
	EnsureCheckmarksLoaded();
	CheckmarksCache().mode = std::clamp(mode, 0, 4);
	PersistCheckmarksState();
}

[[nodiscard]] Main::Session *ResolveFallbackSession() {
	if (!Core::IsAppLaunched()) {
		return nullptr;
	}
	if (const auto active = Core::App().activeWindow()) {
		if (const auto ctrl = active->sessionController()) {
			return &ctrl->session();
		}
	}
	for (const auto &acc : Core::App().domain().orderedAccounts()) {
		if (acc->sessionExists()) {
			return &acc->session();
		}
	}
	return nullptr;
}

void DrawClassicCheckmarkPreview(
		QPainter &p,
		const QRect &rect,
		bool isRead,
		const QColor &color) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	QPen pen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	const double cx = rect.center().x();
	const double cy = rect.center().y();
	auto drawOne = [&](double dx) {
		QPainterPath path;
		path.moveTo(cx + dx - 4.5, cy + 0.5);
		path.lineTo(cx + dx - 1.5, cy + 3.5);
		path.lineTo(cx + dx + 4.5, cy - 3.5);
		p.drawPath(path);
	};
	if (isRead) {
		drawOne(-2.5);
		drawOne(2.5);
	} else {
		drawOne(0.0);
	}
	p.restore();
}

[[nodiscard]] QString SectionIconsDirPath() {
	return cWorkingDir() + u"tdata/MediaTok_Avatars/section_icons"_q;
}

[[nodiscard]] QString SectionIconsConfigPath() {
	return SectionIconsDirPath() + u"/config.json"_q;
}

struct SectionIconEntry {
	QString key;
	QString title;
};

const std::vector<SectionIconEntry> &SectionIconCatalog() {
	static const std::vector<SectionIconEntry> kCatalog = {
		{ u"section/mediatok"_q, u"MediaTok: AI, Видео, Войсмод"_q },
		{ u"mediatok/designCategory"_q, u"Дизайн"_q },
		{ u"mediatok/designStudio"_q, u"Студия Дизайна MediaTok"_q },
		{ u"section/ghost"_q, u"Режим призрака и скрытность"_q },
		{ u"section/filters"_q, u"Фильтры"_q },
		{ u"section/general"_q, u"Общие настройки"_q },
		{ u"section/appearance"_q, u"Внешний вид"_q },
		{ u"section/chats"_q, u"Чаты"_q },
		{ u"section/other"_q, u"Прочее"_q },
		{ u"mediatok/updateCenter"_q, u"Обновление"_q },
		{ u"mediatok/tonkeeperWallet"_q, u"Tonkeeper"_q },
		{ u"mediatok/checkmarks"_q, u"Галочки прочтения"_q },
		{ u"mediatok/sectionIcons"_q, u"Иконки разделов"_q },
		{ u"mediatok/autoDelete"_q, u"Таймеры автоудаления"_q },
		{ u"mediatok/shadowIgnore"_q, u"Теневой игнор"_q },
		{ u"mediatok/fontsStudio"_q, u"Студия шрифтов"_q },
		{ u"mediatok/antiCasinoKeywords"_q, u"Анти-Казино и Фильтр слов"_q },
		{ u"mediatok/builtInProxies"_q, u"Встроенные прокси"_q },
		{ u"mediatok/geminiApiKey"_q, u"Gemini API"_q },
		{ u"mediatok/voicemodPreset"_q, u"Voicemod"_q },
	};
	return kCatalog;
}

struct SectionIconsCacheState {
	bool loaded = false;
	std::map<QString, QString> keyToFile;
	std::map<QString, QImage> fileToImage;
};

SectionIconsCacheState &SectionIconsCache() {
	static SectionIconsCacheState state;
	return state;
}

rpl::event_stream<> &SectionIconsChangedStream() {
	static rpl::event_stream<> stream;
	return stream;
}

void EnsureSectionIconsLoaded() {
	auto &s = SectionIconsCache();
	if (s.loaded) {
		return;
	}
	s.loaded = true;
	s.keyToFile.clear();
	s.fileToImage.clear();
	const auto obj = ReadJsonObject(SectionIconsConfigPath());
	const auto iconsObj = obj.value(u"icons"_q).toObject();
	const auto dir = SectionIconsDirPath();
	for (auto it = iconsObj.begin(); it != iconsObj.end(); ++it) {
		const auto fileName = it.value().toString().trimmed();
		if (fileName.isEmpty() || fileName.contains('/') || fileName.contains('\\')) {
			continue;
		}
		const auto fullPath = dir + u"/"_q + fileName;
		if (!QFileInfo::exists(fullPath)) {
			continue;
		}
		s.keyToFile[it.key()] = fileName;
		if (s.fileToImage.find(fileName) == s.fileToImage.end()) {
			QImage img(fullPath);
			if (!img.isNull()) {
				s.fileToImage[fileName] = img.convertToFormat(
					QImage::Format_ARGB32_Premultiplied);
			}
		}
	}
}

void SaveSectionIconsConfig() {
	EnsureSectionIconsLoaded();
	QJsonObject iconsObj;
	for (const auto &[key, fileName] : SectionIconsCache().keyToFile) {
		iconsObj.insert(key, fileName);
	}
	QJsonObject root;
	root.insert(u"icons"_q, iconsObj);
	WriteJsonAtomic(SectionIconsConfigPath(), root);
}

QImage CachedSectionIconImage(const QString &sectionKey) {
	EnsureSectionIconsLoaded();
	const auto &s = SectionIconsCache();
	const auto it = s.keyToFile.find(sectionKey);
	if (it == s.keyToFile.end()) {
		return {};
	}
	const auto imgIt = s.fileToImage.find(it->second);
	return (imgIt != s.fileToImage.end()) ? imgIt->second : QImage();
}

bool HasCustomSectionIcon(const QString &sectionKey) {
	return !CachedSectionIconImage(sectionKey).isNull();
}

QString SafeSectionIconFileName(const QString &sectionKey) {
	QString clean = sectionKey;
	clean.replace('/', '_');
	clean.replace('\\', '_');
	clean.replace(':', '_');
	clean.replace(' ', '_');
	return clean + u".png"_q;
}

bool SetCustomSectionIconFromFile(
		const QString &sectionKey,
		const QString &srcPath,
		QString *errorOut = nullptr) {
	EnsureSectionIconsLoaded();
	const auto fileName = SafeSectionIconFileName(sectionKey);
	const auto dstPath = SectionIconsDirPath() + u"/"_q + fileName;
	if (!SaveNormalizedPngAtomic(srcPath, dstPath, 128, true, errorOut)) {
		return false;
	}
	QImage loaded(dstPath);
	if (loaded.isNull()) {
		return false;
	}
	auto &s = SectionIconsCache();
	s.keyToFile[sectionKey] = fileName;
	s.fileToImage[fileName] = loaded.convertToFormat(
		QImage::Format_ARGB32_Premultiplied);
	SaveSectionIconsConfig();
	SectionIconsChangedStream().fire({});
	RepaintAllTopLevelWidgets();
	return true;
}

bool SetAllSectionIconsFromFile(
		const QString &srcPath,
		QString *errorOut = nullptr) {
	EnsureSectionIconsLoaded();
	const auto fileName = u"all_sections.png"_q;
	const auto dstPath = SectionIconsDirPath() + u"/"_q + fileName;
	if (!SaveNormalizedPngAtomic(srcPath, dstPath, 128, true, errorOut)) {
		return false;
	}
	QImage loaded(dstPath);
	if (loaded.isNull()) {
		return false;
	}
	auto &s = SectionIconsCache();
	s.fileToImage[fileName] = loaded.convertToFormat(
		QImage::Format_ARGB32_Premultiplied);
	for (const auto &entry : SectionIconCatalog()) {
		s.keyToFile[entry.key] = fileName;
	}
	SaveSectionIconsConfig();
	SectionIconsChangedStream().fire({});
	RepaintAllTopLevelWidgets();
	return true;
}

void ResetSingleSectionIcon(const QString &sectionKey) {
	EnsureSectionIconsLoaded();
	auto &s = SectionIconsCache();
	const auto it = s.keyToFile.find(sectionKey);
	if (it == s.keyToFile.end()) {
		return;
	}
	const auto oldFile = it->second;
	s.keyToFile.erase(it);
	bool stillUsed = false;
	for (const auto &[k, f] : s.keyToFile) {
		if (f == oldFile) {
			stillUsed = true;
			break;
		}
	}
	if (!stillUsed) {
		s.fileToImage.erase(oldFile);
		QFile::remove(SectionIconsDirPath() + u"/"_q + oldFile);
	}
	SaveSectionIconsConfig();
	SectionIconsChangedStream().fire({});
	RepaintAllTopLevelWidgets();
}

void ResetAllSectionIcons() {
	EnsureSectionIconsLoaded();
	auto &s = SectionIconsCache();
	s.keyToFile.clear();
	s.fileToImage.clear();
	QDir dir(SectionIconsDirPath());
	if (dir.exists()) {
		for (const auto &fi : dir.entryInfoList(QStringList{ u"*.png"_q }, QDir::Files)) {
			QFile::remove(fi.absoluteFilePath());
		}
	}
	SaveSectionIconsConfig();
	SectionIconsChangedStream().fire({});
	RepaintAllTopLevelWidgets();
}

[[nodiscard]] QString AutoDelMsConfigPath() {
	return cWorkingDir() + u"tdata/MediaTok_Avatars/autodel_ms.json"_q;
}

struct AutoDelMsCacheState {
	bool loaded = false;
	std::map<int64, int64> peerMs;
};

AutoDelMsCacheState &AutoDelMsCache() {
	static AutoDelMsCacheState state;
	return state;
}

void EnsureAutoDelMsLoaded() {
	auto &s = AutoDelMsCache();
	if (s.loaded) {
		return;
	}
	s.loaded = true;
	s.peerMs.clear();
	const auto obj = ReadJsonObject(AutoDelMsConfigPath());
	const auto mapObj = obj.value(u"peers"_q).toObject();
	for (auto it = mapObj.begin(); it != mapObj.end(); ++it) {
		bool ok = false;
		const int64 id = it.key().toLongLong(&ok);
		const int64 ms = static_cast<int64>(it.value().toDouble(0.0));
		if (ok && id != 0 && ms > 0) {
			s.peerMs[id] = std::clamp<int64>(ms, 50, 604800000);
		}
	}
}

void SaveAutoDelMsConfig() {
	EnsureAutoDelMsLoaded();
	QJsonObject peersObj;
	for (const auto &[id, ms] : AutoDelMsCache().peerMs) {
		if (ms > 0) {
			peersObj.insert(QString::number(id), double(ms));
		}
	}
	QJsonObject root;
	root.insert(u"peers"_q, peersObj);
	WriteJsonAtomic(AutoDelMsConfigPath(), root);
}

QString FormatPeerDisplayName(int64 dialogId) {
	if (PeerData *peer = getPeerFromDialogId(dialogId)) {
		const auto name = peer->name().trimmed();
		const auto user = RealMainUsername(peer).trimmed();
		if (!name.isEmpty() && !user.isEmpty()) {
			return u"%1 (@%2) • %3"_q.arg(name, user).arg(dialogId);
		}
		if (!name.isEmpty()) {
			return u"%1 • %2"_q.arg(name).arg(dialogId);
		}
	}
	return u"ID %1"_q.arg(dialogId);
}

[[nodiscard]] QString VisualEmojiStatusConfigPath() {
	return cWorkingDir() + u"tdata/MediaTok_Avatars/visual_emoji_status.json"_q;
}

struct VisualEmojiStatusCacheState {
	bool loaded = false;
	std::unordered_map<int64, DocumentId> peerEmoji;
};

VisualEmojiStatusCacheState &VisualEmojiStatusCache() {
	static VisualEmojiStatusCacheState state;
	return state;
}

void EnsureVisualEmojiStatusLoaded() {
	auto &s = VisualEmojiStatusCache();
	if (s.loaded) {
		return;
	}
	s.loaded = true;
	s.peerEmoji.clear();
	const auto obj = ReadJsonObject(VisualEmojiStatusConfigPath());
	const auto mapObj = obj.value(u"peers"_q).toObject();
	for (auto it = mapObj.begin(); it != mapObj.end(); ++it) {
		bool okId = false;
		bool okDoc = false;
		const int64 did = it.key().toLongLong(&okId);
		const uint64 doc = it.value().toString().toULongLong(&okDoc);
		if (okId && okDoc && did != 0 && doc != 0) {
			s.peerEmoji[did] = DocumentId(doc);
		}
	}
}

} // namespace

DocumentId VisualEmojiStatusId(not_null<const PeerData*> peer) {
	if (VisualBadgeMode(peer) == 5) {
		return DocumentId(0);
	}
	EnsureVisualEmojiStatusLoaded();
	const auto &m = VisualEmojiStatusCache().peerEmoji;
	const auto it = m.find(VisualDialogId(peer));
	return (it != m.end()) ? it->second : DocumentId(0);
}

void SetVisualEmojiStatusId(int64 dialogId, DocumentId docId) {
	EnsureVisualEmojiStatusLoaded();
	auto &m = VisualEmojiStatusCache().peerEmoji;
	if (docId == 0) {
		m.erase(dialogId);
	} else {
		m[dialogId] = docId;
	}
	QJsonObject peersObj;
	for (const auto &[id, d] : m) {
		if (d != 0) {
			peersObj.insert(QString::number(id), QString::number(uint64(d)));
		}
	}
	QJsonObject root;
	root.insert(u"peers"_q, peersObj);
	WriteJsonAtomic(VisualEmojiStatusConfigPath(), root);
	RepaintAllTopLevelWidgets();
}

int CheckmarkStyleMode() {
	EnsureCheckmarksLoaded();
	return CheckmarksCache().mode;
}

QString CheckmarkStyleSummary() {
	EnsureCheckmarksLoaded();
	const auto &s = CheckmarksCache();
	if (s.mode == 1) {
		return u"Минимал-точка"_q;
	}
	if (s.mode == 2) {
		return u"Свои PNG"_q;
	}
	if (s.mode == 3) {
		return u"Символы (%1 / %2)"_q.arg(s.deliveredEmoji, s.readEmoji);
	}
	if (s.mode == 4) {
		return u"Custom Emoji"_q;
	}
	if (!s.deliveredHex.isEmpty() || !s.readHex.isEmpty()) {
		return u"Классика (свой цвет)"_q;
	}
	return u"Классика"_q;
}

bool PaintCustomCheckmark(
		QPainter &p,
		const QRect &rect,
		bool isRead,
		const QColor &color,
		Main::Session *session) {
	EnsureCheckmarksLoaded();
	const auto &s = CheckmarksCache();
	const auto customOpt = ParseHexColorString(isRead ? s.readHex : s.deliveredHex);
	const QColor effectiveColor = customOpt
		? EnsureContrastForTheme(*customOpt, color)
		: color;

	if (s.mode == 0) {
		if (!customOpt) {
			return false;
		}
		DrawClassicCheckmarkPreview(p, rect, isRead, effectiveColor);
		return true;
	}
	if (s.mode == 1) {
		p.save();
		p.setRenderHint(QPainter::Antialiasing, true);
		const QPointF center(
			rect.x() + rect.width() * 0.5,
			rect.y() + rect.height() * 0.5);
		if (isRead) {
			p.setPen(Qt::NoPen);
			p.setBrush(effectiveColor);
			p.drawEllipse(center, 3.6, 3.6);
		} else {
			QColor ringColor = effectiveColor;
			ringColor.setAlphaF(std::min(1.0, ringColor.alphaF() * 0.9));
			p.setPen(QPen(ringColor, 1.5));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(center, 3.2, 3.2);
		}
		p.restore();
		return true;
	}
	if (s.mode == 2) {
		const QImage &img = isRead ? s.readImg : s.deliveredImg;
		if (img.isNull()) {
			return false;
		}
		const double side = double(std::clamp(
			std::min(rect.width(), rect.height()),
			12,
			16));
		const QRectF dst(
			rect.x() + (rect.width() - side) * 0.5,
			rect.y() + (rect.height() - side) * 0.5,
			side,
			side);
		p.save();
		p.setRenderHints(
			QPainter::Antialiasing | QPainter::SmoothPixmapTransform,
			true);
		p.drawImage(dst, img);
		p.restore();
		return true;
	}
	if (s.mode == 3) {
		const QString &glyph = isRead ? s.readEmoji : s.deliveredEmoji;
		if (glyph.isEmpty()) {
			return false;
		}
		p.save();
		p.setRenderHints(
			QPainter::Antialiasing | QPainter::TextAntialiasing,
			true);
		QFont emojiFont(u"Segoe UI Emoji"_q);
		emojiFont.setPixelSize(std::clamp(std::min(rect.width(), rect.height()) - 2, 10, 14));
		p.setFont(emojiFont);
		p.setPen(effectiveColor);
		p.drawText(rect, Qt::AlignCenter, glyph);
		p.restore();
		return true;
	}
	if (s.mode == 4) {
		const DocumentId docId = isRead ? s.readDocId : s.deliveredDocId;
		if (docId == 0) {
			DrawClassicCheckmarkPreview(p, rect, isRead, effectiveColor);
			return true;
		}
		Main::Session *activeSession = session ? session : ResolveFallbackSession();
		if (!activeSession) {
			DrawClassicCheckmarkPreview(p, rect, isRead, effectiveColor);
			return true;
		}
		struct SessionEmojiCache {
			Main::Session *session = nullptr;
			std::unordered_map<uint64, std::unique_ptr<Ui::Text::CustomEmoji>> map;
		};
		static std::vector<std::shared_ptr<SessionEmojiCache>> caches;
		std::shared_ptr<SessionEmojiCache> bucket;
		for (const auto &entry : caches) {
			if (entry->session == activeSession) {
				bucket = entry;
				break;
			}
		}
		if (!bucket) {
			bucket = std::make_shared<SessionEmojiCache>();
			bucket->session = activeSession;
			caches.push_back(bucket);
			activeSession->lifetime().add([activeSession] {
				caches.erase(
					std::remove_if(
						caches.begin(),
						caches.end(),
						[activeSession](const std::shared_ptr<SessionEmojiCache> &e) {
							return e->session == activeSession;
						}),
					caches.end());
			});
		}
		auto it = bucket->map.find(uint64(docId));
		if (it == bucket->map.end()) {
			if (bucket->map.size() > 32) {
				bucket->map.clear();
			}
			auto created = activeSession->data().customEmojiManager().create(
				docId,
				[] { RepaintAllTopLevelWidgets(); },
				Data::CustomEmojiSizeTag::Normal);
			it = bucket->map.emplace(uint64(docId), std::move(created)).first;
		}
		if (!it->second) {
			DrawClassicCheckmarkPreview(p, rect, isRead, effectiveColor);
			return true;
		}
		const int side = std::clamp(std::min(rect.width(), rect.height()), 12, 16);
		const int dpr = std::max(1, style::DevicePixelRatio());
		const int framePx = std::max<int>(
			1,
			int(Data::FrameSizeFromTag(Data::CustomEmojiSizeTag::Normal) / dpr));
		const double sc = double(side) / double(framePx);
		const double dx = rect.x() + (rect.width() - side) * 0.5;
		const double dy = rect.y() + (rect.height() - side) * 0.5;

		QImage scratch(side * dpr, side * dpr, QImage::Format_ARGB32_Premultiplied);
		scratch.setDevicePixelRatio(dpr);
		scratch.fill(Qt::transparent);
		{
			Painter sp(&scratch);
			sp.scale(sc, sc);
			Ui::Text::CustomEmoji::Context ctx{
				.textColor = effectiveColor,
				.now = crl::now(),
				.paused = false,
			};
			it->second->paint(sp, ctx);
		}
		p.save();
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		p.drawImage(QPointF(dx, dy), scratch);
		p.restore();
		return true;
	}
	return false;
}

void ShowCheckmarkStudioBox(not_null<Window::SessionController*> controller) {
	EnsureCheckmarksLoaded();
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Стиль галочек прочтения"_q));
		box->setWidth(st::boxWideWidth);

		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		const auto preview = container->add(object_ptr<Ui::RpWidget>(container));
		preview->resize(st::boxWideWidth, 74);
		preview->setMinimumHeight(74);
		const QPointer<Ui::RpWidget> weakPreview = preview;
		preview->paintRequest(
		) | rpl::on_next([=] {
			if (!weakPreview) {
				return;
			}
			Painter p(weakPreview.data());
			p.setRenderHints(
				QPainter::Antialiasing | QPainter::SmoothPixmapTransform,
				true);
			const int w = weakPreview->width();
			const int h = weakPreview->height();
			const int pad = 22;
			const int gap = 12;
			const int cardW = std::max(80, (w - pad * 2 - gap) / 2);
			const int cardH = h - 12;

			auto paintCard = [&](int x, const QString &caption, const QString &timeStr, bool isRead) {
				const QRect cardRect(x, 6, cardW, cardH);
				QPainterPath path;
				path.addRoundedRect(cardRect, 10, 10);
				p.fillPath(path, st::windowBgOver->c);

				p.setFont(st::semiboldFont);
				p.setPen(st::windowFg->c);
				p.drawText(
					QRect(x + 12, 12, cardW - 24, 20),
					Qt::AlignLeft | Qt::AlignVCenter,
					caption);

				p.setFont(st::normalFont);
				p.setPen(st::windowSubTextFg->c);
				const QRect timeRect(x + 12, 36, cardW - 44, 20);
				p.drawText(timeRect, Qt::AlignLeft | Qt::AlignVCenter, timeStr);

				const QRect iconRect(x + cardW - 30, 38, 18, 16);
				const QColor fg = st::windowActiveTextFg->c;
				Main::Session *sess = weakCtrl.get() ? &weakCtrl.get()->session() : nullptr;
				if (!PaintCustomCheckmark(p, iconRect, isRead, fg, sess)) {
					DrawClassicCheckmarkPreview(p, iconRect, isRead, fg);
				}
			};

			paintCard(pad, u"Доставлено"_q, u"12:00"_q, false);
			paintCard(pad + cardW + gap, u"Прочитано"_q, u"12:01"_q, true);
		}, preview->lifetime());

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Режим галочек"_q));

		const auto modeGroup = std::make_shared<Ui::RadiobuttonGroup>(
			CheckmarkStyleMode());
		const std::pair<int, QString> modes[] = {
			{ 0, u"Классические галочки"_q },
			{ 1, u"Минималистичная точка"_q },
			{ 4, u"Telegram Premium / Custom Emoji (адаптируются под светлую и тёмную тему)"_q },
			{ 3, u"Свои символы (текст / глиф)"_q },
			{ 2, u"Свои PNG-файлы"_q },
		};
		for (const auto &[val, label] : modes) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				modeGroup,
				val,
				label,
				st::autolockButton));
		}

		modeGroup->setChangedCallback([=](int value) {
			SaveCheckmarksMode(value);
			if (weakPreview) {
				weakPreview->update();
			}
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(u"Стиль галочек: %1"_q.arg(CheckmarkStyleSummary()));
			}
		});

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Цвет точки и галочек (#HEX, отдельно для Доставлено и Прочитано)"_q));
		const auto delivHexField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"#HEX цвет «Доставлено» (пусто = цвет темы)"_q),
			CheckmarksCache().deliveredHex));
		const auto readHexField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"#HEX цвет «Прочитано» (пусто = цвет темы)"_q),
			CheckmarksCache().readHex));
		const QPointer<Ui::InputField> weakDelivHex = delivHexField;
		const QPointer<Ui::InputField> weakReadHex = readHexField;

		auto applyColors = [=](const QString &dHex, const QString &rHex) {
			if (weakDelivHex) weakDelivHex->setText(dHex);
			if (weakReadHex) weakReadHex->setText(rHex);
			EnsureCheckmarksLoaded();
			CheckmarksCache().deliveredHex = dHex.trimmed();
			CheckmarksCache().readHex = rHex.trimmed();
			PersistCheckmarksState();
			if (weakPreview) weakPreview->update();
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(dHex.isEmpty() && rHex.isEmpty()
					? u"Цвет галочек и точки сброшен к цвету темы"_q
					: u"Цвет галочек и точки обновлён"_q);
			}
		};

		const std::tuple<QString, QString, QString> colorPresets[] = {
			{ u"Стандартный из темы"_q, QString(), QString() },
			{ u"Небесный / Изумрудный (#94A3B8 -> #10B981)"_q, u"#94A3B8"_q, u"#10B981"_q },
			{ u"Серебро / Синий акцент (#9CA3AF -> #3B82F6)"_q, u"#9CA3AF"_q, u"#3B82F6"_q },
			{ u"Лаванда / Фиолетовый (#A78BFA -> #7C3AED)"_q, u"#A78BFA"_q, u"#7C3AED"_q },
			{ u"Янтарный / Алый (#FBBF24 -> #EF4444)"_q, u"#FBBF24"_q, u"#EF4444"_q },
		};
		for (const auto &[pName, dC, rC] : colorPresets) {
			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(pName),
				st::infoProfileButton))->setClickedCallback([=] {
				applyColors(dC, rC);
			});
		}
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать цвет «Доставлено» в палитре..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const auto cur = ParseHexColorString(weakDelivHex ? weakDelivHex->getLastText() : QString())
				.value_or(st::windowSubTextFg->c);
			const QColor picked = QColorDialog::getColor(
				cur,
				QApplication::activeWindow(),
				u"Цвет «Доставлено»"_q);
			if (picked.isValid()) {
				const auto hex = picked.name(QColor::HexRgb).toUpper();
				const auto r = weakReadHex ? weakReadHex->getLastText().trimmed() : CheckmarksCache().readHex;
				applyColors(hex, r);
			}
		});
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать цвет «Прочитано» в палитре..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const auto cur = ParseHexColorString(weakReadHex ? weakReadHex->getLastText() : QString())
				.value_or(st::windowActiveTextFg->c);
			const QColor picked = QColorDialog::getColor(
				cur,
				QApplication::activeWindow(),
				u"Цвет «Прочитано»"_q);
			if (picked.isValid()) {
				const auto hex = picked.name(QColor::HexRgb).toUpper();
				const auto d = weakDelivHex ? weakDelivHex->getLastText().trimmed() : CheckmarksCache().deliveredHex;
				applyColors(d, hex);
			}
		});
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Применить свои #HEX цвета из полей выше"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const auto d = weakDelivHex ? weakDelivHex->getLastText().trimmed() : QString();
			const auto r = weakReadHex ? weakReadHex->getLastText().trimmed() : QString();
			if (!d.isEmpty() && !ParseHexColorString(d)) {
				if (const auto ctrl = weakCtrl.get()) ctrl->showToast(u"Неверный #HEX для «Доставлено» (пример: #38BDF8)"_q);
				return;
			}
			if (!r.isEmpty() && !ParseHexColorString(r)) {
				if (const auto ctrl = weakCtrl.get()) ctrl->showToast(u"Неверный #HEX для «Прочитано» (пример: #10B981)"_q);
				return;
			}
			applyColors(d, r);
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Telegram Premium / Custom Emoji вместо галочек"_q));
		const auto delivDocField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Вставьте Custom Emoji или DocumentId для «Доставлено»"_q),
			CheckmarksCache().deliveredDocId != 0
				? QString::number(uint64(CheckmarksCache().deliveredDocId))
				: QString()));
		const auto readDocField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Вставьте Custom Emoji или DocumentId для «Прочитано»"_q),
			CheckmarksCache().readDocId != 0
				? QString::number(uint64(CheckmarksCache().readDocId))
				: QString()));
		const QPointer<Ui::InputField> weakDelivDoc = delivDocField;
		const QPointer<Ui::InputField> weakReadDoc = readDocField;

		auto parseDocFromField = [](QPointer<Ui::InputField> field) -> DocumentId {
			if (!field) return DocumentId(0);
			const auto tags = field->getTextWithTags();
			for (const auto &tag : tags.tags) {
				if (Ui::InputField::IsCustomEmojiLink(tag.id)) {
					const auto data = Ui::InputField::CustomEmojiEntityData(tag.id);
					if (const auto id = Data::ParseCustomEmojiData(data); id != 0) {
						return id;
					}
				}
			}
			bool ok = false;
			const uint64 num = field->getLastText().trimmed().toULongLong(&ok);
			return (ok && num != 0) ? DocumentId(num) : DocumentId(0);
		};

		auto openCustomEmojiPicker = [=](bool forRead) {
			const auto c = weakCtrl.get();
			if (!c) return;
			const auto &stickers = c->session().data().stickers();
			const auto &sets = stickers.sets();
			auto &statuses = c->session().data().emojiStatuses();
			statuses.refreshRecent();

			struct Choice {
				DocumentId id = 0;
				QString pack;
			};
			std::vector<Choice> items;
			QSet<uint64> seen;
			for (const auto setId : stickers.emojiSetsOrder()) {
				const auto it = sets.find(setId);
				if (it == sets.end()) continue;
				const auto *set = it->second.get();
				const auto &list = !set->stickers.empty() ? set->stickers : set->covers;
				int perPack = 0;
				for (const auto &doc : list) {
					if (doc->id != 0 && !seen.contains(uint64(doc->id))) {
						seen.insert(uint64(doc->id));
						items.push_back({ doc->id, set->title });
						if (++perPack >= 14 || items.size() >= 100) break;
					}
				}
				if (items.size() >= 100) break;
			}
			for (const auto &st : statuses.list(Data::EmojiStatuses::Type::Recent)) {
				const auto did = st.documentId ? st.documentId : (st.collectible ? st.collectible->documentId : DocumentId(0));
				if (did != 0 && !seen.contains(uint64(did))) {
					seen.insert(uint64(did));
					items.push_back({ did, u"Недавние"_q });
					if (items.size() >= 120) break;
				}
			}
			if (items.empty()) {
				for (const auto setId : stickers.featuredEmojiSetsOrder()) {
					const auto it = sets.find(setId);
					if (it == sets.end()) continue;
					const auto *set = it->second.get();
					const auto &list = !set->stickers.empty() ? set->stickers : set->covers;
					int perPack = 0;
					for (const auto &doc : list) {
						if (doc->id != 0 && !seen.contains(uint64(doc->id))) {
							seen.insert(uint64(doc->id));
							items.push_back({ doc->id, set->title });
							if (++perPack >= 12 || items.size() >= 80) break;
						}
					}
					if (items.size() >= 80) break;
				}
			}
			if (items.empty()) {
				c->showToast(u"Откройте панель эмодзи в любом чате или вставьте Custom Emoji прямо в поле выше"_q);
				return;
			}
			c->show(Box([=](not_null<Ui::GenericBox*> ebox) {
				ebox->setTitle(rpl::single(forRead
					? u"Выбор Custom Emoji для «Прочитано»"_q
					: u"Выбор Custom Emoji для «Доставлено»"_q));
				ebox->setWidth(st::boxWideWidth);
				int count = 0;
				for (const auto &ch : items) {
					if (count >= 80) break;
					const auto docId = ch.id;
					const auto label = ch.pack.isEmpty()
						? u"Custom Emoji #%1"_q.arg(uint64(docId))
						: u"%1 (#%2)"_q.arg(ch.pack).arg(uint64(docId));
					const auto rowBtn = ebox->verticalLayout()->add(object_ptr<Ui::SettingsButton>(
						ebox,
						rpl::single(label),
						st::settingsButton));
					const auto iconW = Ui::CreateChild<Ui::RpWidget>(rowBtn);
					const QPointer<Ui::RpWidget> weakIcon = iconW;
					const int side = style::ConvertScale(22);
					iconW->setAttribute(Qt::WA_TransparentForMouseEvents);
					iconW->resize(side, side);
					iconW->show();
					auto handle = std::make_shared<std::unique_ptr<Ui::Text::CustomEmoji>>(
						c->session().data().customEmojiManager().create(
							docId,
							[=] { if (weakIcon) weakIcon->update(); },
							Data::CustomEmojiSizeTag::Normal));
					rowBtn->sizeValue() | rpl::on_next([=, left = st::settingsButton.iconLeft](QSize sz) {
						if (weakIcon) weakIcon->moveToLeft(left, (sz.height() - side) / 2, sz.width());
					}, iconW->lifetime());
					iconW->paintRequest() | rpl::on_next([=] {
						if (!weakIcon || !handle || !*handle) return;
						Painter ip(weakIcon.data());
						const auto framePx = std::max(
							1,
							Data::FrameSizeFromTag(Data::CustomEmojiSizeTag::Normal) / style::DevicePixelRatio());
						const double sc = double(side) / double(framePx);
						ip.save();
						ip.scale(sc, sc);
						(*handle)->paint(ip, Ui::Text::CustomEmoji::Context{
							.textColor = st::windowFg->c,
							.now = crl::now(),
							.paused = false,
						});
						ip.restore();
					}, iconW->lifetime());
					rowBtn->setClickedCallback([=] {
						if (forRead) {
							if (weakReadDoc) weakReadDoc->setText(QString::number(uint64(docId)));
							CheckmarksCache().readDocId = docId;
						} else {
							if (weakDelivDoc) weakDelivDoc->setText(QString::number(uint64(docId)));
							CheckmarksCache().deliveredDocId = docId;
						}
						CheckmarksCache().mode = 4;
						PersistCheckmarksState();
						if (weakBox) {
							modeGroup->setValue(4);
							if (weakPreview) weakPreview->update();
						}
						ebox->closeBox();
					});
					++count;
				}
				ebox->addButton(tr::lng_cancel(), [=] { ebox->closeBox(); });
			}));
		};

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать Custom Emoji из моих паков для «Доставлено»..."_q),
			st::infoProfileButton))->setClickedCallback([=] { openCustomEmojiPicker(false); });
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать Custom Emoji из моих паков для «Прочитано»..."_q),
			st::infoProfileButton))->setClickedCallback([=] { openCustomEmojiPicker(true); });
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Применить Custom Emoji из полей выше"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const auto dDoc = parseDocFromField(weakDelivDoc);
			const auto rDoc = parseDocFromField(weakReadDoc);
			if (dDoc == 0 && rDoc == 0) {
				if (const auto ctrl = weakCtrl.get()) {
					ctrl->showToast(u"Вставьте Custom Emoji или выберите его из списка паков"_q);
				}
				return;
			}
			CheckmarksCache().deliveredDocId = dDoc != 0 ? dDoc : rDoc;
			CheckmarksCache().readDocId = rDoc != 0 ? rDoc : dDoc;
			CheckmarksCache().mode = 4;
			PersistCheckmarksState();
			if (weakBox) {
				modeGroup->setValue(4);
				if (weakPreview) weakPreview->update();
			}
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(u"Custom Emoji галочки применены"_q);
			}
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Свои символы вместо галочек"_q));
		const auto delivEmojiField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Символ «Доставлено» (напр. ○ или +)"_q),
			CheckmarksCache().deliveredEmoji));
		const auto readEmojiField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Символ «Прочитано» (напр. ● или ++)"_q),
			CheckmarksCache().readEmoji));
		const QPointer<Ui::InputField> weakDelivField = delivEmojiField;
		const QPointer<Ui::InputField> weakReadField = readEmojiField;

		auto applyEmojiPair = [=](const QString &d, const QString &r) {
			if (weakDelivField) weakDelivField->setText(d);
			if (weakReadField) weakReadField->setText(r);
			SaveCheckmarksConfig(3, d, r);
			if (weakBox) {
				modeGroup->setValue(3);
				if (weakPreview) weakPreview->update();
			}
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(u"Символы-галочки применены: %1 / %2"_q.arg(d, r));
			}
		};

		const std::pair<QString, QString> presets[] = {
			{ u"○"_q, u"●"_q },
			{ u"◇"_q, u"◆"_q },
			{ u"·"_q, u"••"_q },
			{ u"["_q, u"[]"_q },
		};
		for (const auto &[d, r] : presets) {
			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Набор: %1 (доставлено) -> %2 (прочитано)"_q.arg(d, r)),
				st::infoProfileButton))->setClickedCallback([=] {
				applyEmojiPair(d, r);
			});
		}
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Применить свои символы из полей выше"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const auto d = weakDelivField ? weakDelivField->getLastText().trimmed() : u"○"_q;
			const auto r = weakReadField ? weakReadField->getLastText().trimmed() : u"●"_q;
			applyEmojiPair(d.isEmpty() ? u"○"_q : d, r.isEmpty() ? u"●"_q : r);
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Свои PNG-файлы"_q));

		auto pngStatusText = [] {
			EnsureCheckmarksLoaded();
			const auto &s = CheckmarksCache();
			const auto d = s.deliveredImg.isNull() ? u"не задано"_q : u"задано"_q;
			const auto r = s.readImg.isNull() ? u"не задано"_q : u"задано"_q;
			return u"Доставлено: %1  |  Прочитано: %2"_q.arg(d, r);
		};
		const auto statusVar = std::make_shared<rpl::variable<QString>>(pngStatusText());
		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			statusVar->value(),
			st::boxDividerLabel));

		auto makePickHandler = [=](bool isRead) {
			return [=] {
				if (!weakBox) {
					return;
				}
				const auto title = isRead
					? u"Выберите PNG для статуса «Прочитано»"_q
					: u"Выберите PNG для статуса «Доставлено»"_q;
				FileDialog::GetOpenPath(
					weakBox.data(),
					title,
					FileDialog::ImagesFilter(),
					[=](FileDialog::OpenResult &&res) {
						if (res.paths.isEmpty()) {
							return;
						}
						QString err;
						if (!SaveNormalizedPngAtomic(
								res.paths.front(),
								CheckmarkPngPath(isRead),
								128,
								false,
								&err)) {
							if (const auto ctrl = weakCtrl.get()) {
								ctrl->showToast(err);
							}
							return;
						}
						ReloadCheckmarksCache();
						SaveCheckmarksMode(2);
						if (weakBox) {
							modeGroup->setValue(2);
							*statusVar = pngStatusText();
							if (weakPreview) {
								weakPreview->update();
							}
						}
						if (const auto ctrl = weakCtrl.get()) {
							ctrl->showToast(isRead
								? u"PNG для «Прочитано» сохранено и применено"_q
								: u"PNG для «Доставлено» сохранено и применено"_q);
						}
					});
			};
		};

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать PNG для «Доставлено»..."_q),
			st::infoProfileButton))->setClickedCallback(makePickHandler(false));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать PNG для «Прочитано»..."_q),
			st::infoProfileButton))->setClickedCallback(makePickHandler(true));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Сбросить всё к стандартным классическим галочкам"_q),
			st::infoBlockButton))->setClickedCallback([=] {
			QFile::remove(CheckmarkPngPath(false));
			QFile::remove(CheckmarkPngPath(true));
			CheckmarksCache().deliveredHex.clear();
			CheckmarksCache().readHex.clear();
			CheckmarksCache().deliveredDocId = 0;
			CheckmarksCache().readDocId = 0;
			CheckmarksCache().mode = 0;
			PersistCheckmarksState();
			ReloadCheckmarksCache();
			if (weakBox) {
				modeGroup->setValue(0);
				if (weakDelivHex) weakDelivHex->setText(QString());
				if (weakReadHex) weakReadHex->setText(QString());
				*statusVar = pngStatusText();
				if (weakPreview) {
					weakPreview->update();
				}
			}
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(u"Галочки сброшены к стандартным"_q);
			}
		});

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) {
				weakBox->closeBox();
			}
		});
	}));
}

int CustomSectionIconCount() {
	EnsureSectionIconsLoaded();
	return int(SectionIconsCache().keyToFile.size());
}

void BindSectionCustomIcon(
		Ui::SettingsButton *button,
		const QString &sectionKey,
		const style::SettingsButton *stPtr) {
	if (!button || sectionKey.isEmpty()) {
		return;
	}
	const auto &st = stPtr ? *stPtr : st::settingsButton;

	const int maxIconSide = style::ConvertScale(56);
	QPointer<QWidget> defaultIcon;
	for (auto *obj : button->children()) {
		auto *w = qobject_cast<QWidget*>(obj);
		if (!w) {
			continue;
		}
		if (w->testAttribute(Qt::WA_TransparentForMouseEvents)
			&& !dynamic_cast<Ui::FlatLabel*>(w)
			&& w->width() > 0 && w->width() <= maxIconSide
			&& w->height() > 0 && w->height() <= maxIconSide) {
			defaultIcon = w;
			break;
		}
	}

	const auto overlay = Ui::CreateChild<Ui::RpWidget>(button);
	const QPointer<Ui::RpWidget> weakOverlay = overlay;
	const int side = (defaultIcon && defaultIcon->width() >= style::ConvertScale(18))
		? std::clamp(defaultIcon->width(), style::ConvertScale(20), style::ConvertScale(32))
		: style::ConvertScale(24);
	overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
	overlay->resize(side, side);
	overlay->raise();

	button->sizeValue(
	) | rpl::on_next([=, left = st.iconLeft](QSize size) {
		if (weakOverlay) {
			const int x = (defaultIcon && defaultIcon->x() > 0) ? defaultIcon->x() : left;
			weakOverlay->moveToLeft(
				x,
				(size.height() - side) / 2,
				size.width());
		}
	}, overlay->lifetime());

	overlay->paintRequest(
	) | rpl::on_next([=] {
		if (!weakOverlay) {
			return;
		}
		const QImage img = CachedSectionIconImage(sectionKey);
		if (img.isNull()) {
			return;
		}
		QPainter p(weakOverlay.data());
		p.setRenderHints(
			QPainter::Antialiasing | QPainter::SmoothPixmapTransform,
			true);
		QPainterPath clip;
		const double radius = double(side) * 0.25;
		clip.addRoundedRect(QRectF(0.0, 0.0, double(side), double(side)), radius, radius);
		p.setClipPath(clip);
		p.drawImage(QRectF(0.0, 0.0, double(side), double(side)), img);
	}, overlay->lifetime());

	SectionIconsChangedStream().events_starting_with(
		{}
	) | rpl::on_next([=] {
		const bool has = HasCustomSectionIcon(sectionKey);
		if (defaultIcon) {
			defaultIcon->setVisible(!has);
		}
		if (weakOverlay) {
			weakOverlay->setVisible(has);
			if (has) {
				weakOverlay->update();
			}
		}
	}, overlay->lifetime());
}

void ShowSectionIconStudioBox(not_null<Window::SessionController*> controller) {
	EnsureSectionIconsLoaded();
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Иконки разделов"_q));
		box->setWidth(st::boxWideWidth);

		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		auto summaryProducer = SectionIconsChangedStream().events_starting_with(
			{}
		) | rpl::map([] {
			return u"Настроено кастомных иконок: %1 из %2. Выберите 1 фото сразу для всех разделов или настройте каждый раздел отдельно."_q
				.arg(CustomSectionIconCount())
				.arg(SectionIconCatalog().size());
		});
		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			std::move(summaryProducer),
			st::boxLabel));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"1 фото → на все разделы"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (!weakBox) {
				return;
			}
			FileDialog::GetOpenPath(
				weakBox.data(),
				u"Выберите фото или PNG для всех разделов"_q,
				FileDialog::ImagesFilter(),
				[=](FileDialog::OpenResult &&res) {
					if (res.paths.isEmpty()) {
						return;
					}
					QString err;
					if (!SetAllSectionIconsFromFile(res.paths.front(), &err)) {
						if (const auto ctrl = weakCtrl.get()) {
							ctrl->showToast(err);
						}
						return;
					}
					if (const auto ctrl = weakCtrl.get()) {
						ctrl->showToast(u"Иконка применена ко всем разделам настроек"_q);
					}
				});
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Сбросить все иконки"_q),
			st::infoBlockButton))->setClickedCallback([=] {
			ResetAllSectionIcons();
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(u"Все иконки разделов сброшены к стандартным"_q);
			}
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Отдельные разделы"_q));

		for (const auto &entry : SectionIconCatalog()) {
			const auto key = entry.key;
			const auto title = entry.title;

			auto rowTitle = SectionIconsChangedStream().events_starting_with(
				{}
			) | rpl::map([=] {
				return HasCustomSectionIcon(key)
					? (title + u"  •  Своя PNG"_q)
					: title;
			});

			const auto btn = container->add(object_ptr<Ui::SettingsButton>(
				container,
				std::move(rowTitle),
				st::settingsButton));
			const auto thumb = Ui::CreateChild<Ui::RpWidget>(btn);
			const QPointer<Ui::RpWidget> weakThumb = thumb;
			constexpr int kThumbSide = 24;
			thumb->setAttribute(Qt::WA_TransparentForMouseEvents);
			thumb->resize(kThumbSide, kThumbSide);
			thumb->show();
			btn->sizeValue(
			) | rpl::on_next([=](QSize sz) {
				if (weakThumb) {
					weakThumb->moveToLeft(
						st::settingsButton.iconLeft,
						(sz.height() - kThumbSide) / 2,
						sz.width());
				}
			}, thumb->lifetime());
			thumb->paintRequest(
			) | rpl::on_next([=] {
				if (!weakThumb) {
					return;
				}
				QPainter p(weakThumb.data());
				p.setRenderHints(
					QPainter::Antialiasing | QPainter::SmoothPixmapTransform,
					true);
				const QRectF r(0.0, 0.0, double(kThumbSide), double(kThumbSide));
				QPainterPath clip;
				clip.addRoundedRect(r, 6.0, 6.0);
				const QImage img = CachedSectionIconImage(key);
				if (!img.isNull()) {
					p.setClipPath(clip);
					p.drawImage(r, img);
				} else {
					p.fillPath(clip, st::windowBgOver->c);
					p.setPen(QPen(st::windowSubTextFg->c, 1.2));
					p.drawRoundedRect(r.adjusted(1.0, 1.0, -1.0, -1.0), 5.0, 5.0);
				}
			}, thumb->lifetime());
			SectionIconsChangedStream().events(
			) | rpl::on_next([=] {
				if (weakThumb) {
					weakThumb->update();
				}
			}, thumb->lifetime());

			btn->setClickedCallback([=] {
				auto openPicker = [=](QWidget *parentWidget) {
					if (!parentWidget) {
						return;
					}
					FileDialog::GetOpenPath(
						parentWidget,
						u"Выберите PNG-иконку для «%1»"_q.arg(title),
						FileDialog::ImagesFilter(),
						[=](FileDialog::OpenResult &&res) {
							if (res.paths.isEmpty()) {
								return;
							}
							QString err;
							if (!SetCustomSectionIconFromFile(key, res.paths.front(), &err)) {
								if (const auto ctrl = weakCtrl.get()) {
									ctrl->showToast(err);
								}
								return;
							}
							if (const auto ctrl = weakCtrl.get()) {
								ctrl->showToast(u"Иконка обновлена: %1"_q.arg(title));
							}
						});
				};

				if (!HasCustomSectionIcon(key)) {
					openPicker(weakBox.data());
					return;
				}

				const auto ctrl = weakCtrl.get();
				if (!ctrl) {
					return;
				}
				ctrl->show(Box([=](not_null<Ui::GenericBox*> actionBox) {
					actionBox->setTitle(rpl::single(title));
					const QPointer<Ui::GenericBox> weakActionBox = actionBox.get();
					const auto body = actionBox->verticalLayout();

					const auto bigPreview = body->add(object_ptr<Ui::RpWidget>(body));
					bigPreview->resize(st::boxWidth, 84);
					bigPreview->setMinimumHeight(84);
					const QPointer<Ui::RpWidget> weakBig = bigPreview;
					bigPreview->paintRequest(
					) | rpl::on_next([=] {
						if (!weakBig) {
							return;
						}
						const QImage img = CachedSectionIconImage(key);
						if (img.isNull()) {
							return;
						}
						QPainter p(weakBig.data());
						p.setRenderHints(
							QPainter::Antialiasing | QPainter::SmoothPixmapTransform,
							true);
						const double side = 64.0;
						const QRectF r(
							(weakBig->width() - side) * 0.5,
							10.0,
							side,
							side);
						QPainterPath clip;
						clip.addRoundedRect(r, 14.0, 14.0);
						p.setClipPath(clip);
						p.drawImage(r, img);
					}, bigPreview->lifetime());

					body->add(object_ptr<Ui::SettingsButton>(
						body,
						rpl::single(u"Заменить PNG-иконку..."_q),
						st::infoProfileButton))->setClickedCallback([=] {
						if (weakActionBox) {
							weakActionBox->closeBox();
						}
						openPicker(weakBox.data());
					});

					body->add(object_ptr<Ui::SettingsButton>(
						body,
						rpl::single(u"Сбросить этот раздел к стандартной"_q),
						st::infoBlockButton))->setClickedCallback([=] {
						ResetSingleSectionIcon(key);
						if (weakActionBox) {
							weakActionBox->closeBox();
						}
						if (const auto c = weakCtrl.get()) {
							c->showToast(u"Иконка раздела сброшена: %1"_q.arg(title));
						}
					});

					actionBox->addButton(rpl::single(u"Отмена"_q), [=] {
						if (weakActionBox) {
							weakActionBox->closeBox();
						}
					});
				}));
			});
		}

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) {
				weakBox->closeBox();
			}
		});
	}));
}

std::optional<int64> ParseDurationMs(const QString &raw) {
	const auto k = raw.trimmed().toLower();
	if (k.isEmpty()) {
		return std::nullopt;
	}
	if (k == u"0"_q || k == u"off"_q || k == u"выкл"_q || k == u"stop"_q || k == u"disable"_q) {
		return int64(0);
	}
	static const QRegularExpression kRe(
		uR"(^(\d+(?:[.,]\d+)?)\s*(ms|мс|s|sec|сек|с|m|min|мин|м|h|hr|ч|d|д)?$)"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto m = kRe.match(k);
	if (!m.hasMatch()) {
		return std::nullopt;
	}
	auto numStr = m.captured(1);
	numStr.replace(',', '.');
	bool ok = false;
	const double num = numStr.toDouble(&ok);
	if (!ok || num <= 0.0) {
		return std::nullopt;
	}
	const auto unit = m.captured(2).toLower();
	double mult = 1000.0;
	if (unit == u"ms"_q || unit == u"мс"_q) {
		mult = 1.0;
	} else if (unit == u"m"_q || unit == u"min"_q || unit == u"мин"_q || unit == u"м"_q) {
		mult = 60000.0;
	} else if (unit == u"h"_q || unit == u"hr"_q || unit == u"ч"_q) {
		mult = 3600000.0;
	} else if (unit == u"d"_q || unit == u"д"_q) {
		mult = 86400000.0;
	}
	const double rawMs = num * mult;
	if (!std::isfinite(rawMs)) {
		return std::nullopt;
	}
	const double clampedMs = std::clamp(rawMs, 50.0, 604800000.0);
	return static_cast<int64>(std::llround(clampedMs));
}

QString FormatDurationMs(int64 ms) {
	if (ms <= 0) {
		return u"выкл"_q;
	}
	if (ms < 1000 || (ms % 1000 != 0)) {
		return u"%1 мс"_q.arg(ms);
	}
	return FormatDurationShort(int(ms / 1000));
}

int64 AutoDeleteOutgoingMs(int64 dialogId) {
	EnsureAutoDelMsLoaded();
	const auto &msMap = AutoDelMsCache().peerMs;
	if (const auto it = msMap.find(dialogId); it != msMap.end() && it->second > 0) {
		return it->second;
	}
	const int legacySec = AyuSettings::getInstance().autoDeleteOutgoingSeconds(dialogId);
	return legacySec > 0 ? (int64(legacySec) * 1000) : int64(0);
}

void SetAutoDeleteOutgoingMs(int64 dialogId, int64 ms) {
	EnsureAutoDelMsLoaded();
	auto &msMap = AutoDelMsCache().peerMs;
	if (ms <= 0) {
		msMap.erase(dialogId);
		AyuSettings::getInstance().setAutoDeleteOutgoingSeconds(dialogId, 0);
	} else {
		const int64 clamped = std::clamp<int64>(ms, 50, 604800000);
		msMap[dialogId] = clamped;
		if (clamped >= 1000 && (clamped % 1000 == 0)) {
			AyuSettings::getInstance().setAutoDeleteOutgoingSeconds(
				dialogId,
				int(clamped / 1000));
		} else {
			AyuSettings::getInstance().setAutoDeleteOutgoingSeconds(dialogId, 0);
		}
	}
	SaveAutoDelMsConfig();
}

void ClearAllAutoDeleteOutgoingTimers() {
	EnsureAutoDelMsLoaded();
	AutoDelMsCache().peerMs.clear();
	SaveAutoDelMsConfig();
	AyuSettings::getInstance().clearAutoDeleteOutgoingPeers();
}

int ActiveAutoDeleteTimerCount() {
	EnsureAutoDelMsLoaded();
	std::set<int64> ids;
	for (const auto &[id, ms] : AutoDelMsCache().peerMs) {
		if (ms > 0) {
			ids.insert(id);
		}
	}
	for (const auto &[id, sec] : AyuSettings::getInstance().autoDeleteOutgoingPeers()) {
		if (sec > 0) {
			ids.insert(id);
		}
	}
	return int(ids.size());
}

void ShowAutoDeleteTimerBox(
		not_null<Window::SessionController*> controller,
		PeerData *targetPeer) {
	EnsureAutoDelMsLoaded();
	const auto weakCtrl = base::make_weak(controller);
	PeerData *activePeer = targetPeer ? targetPeer : controller->activeChatCurrent().peer();
	const int64 initialDialogId = activePeer ? getDialogIdFromPeer(activePeer) : int64(0);
	const QString activeChatCaption = activePeer
		? u"Текущий чат: %1 (таймер: %2)"_q.arg(
			FormatPeerDisplayName(initialDialogId),
			FormatDurationMs(AutoDeleteOutgoingMs(initialDialogId)))
		: u"Откройте чат или введите ID чата/пользователя ниже."_q;

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Таймеры автоудаления"_q));
		box->setWidth(st::boxWideWidth);

		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(activeChatCaption),
			st::boxLabel));

		const auto peerIdField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"ID чата или пользователя"_q),
			initialDialogId != 0 ? QString::number(initialDialogId) : QString()));

		const int64 curMs = initialDialogId != 0 ? AutoDeleteOutgoingMs(initialDialogId) : 0;
		int initialUnit = 1; // 0 = ms, 1 = s, 2 = min, 3 = h
		QString initialValue = u"30"_q;
		if (curMs > 0) {
			if (curMs < 1000 || (curMs % 1000 != 0)) {
				initialUnit = 0;
				initialValue = QString::number(curMs);
			} else if (curMs % 3600000 == 0) {
				initialUnit = 3;
				initialValue = QString::number(curMs / 3600000);
			} else if (curMs % 60000 == 0) {
				initialUnit = 2;
				initialValue = QString::number(curMs / 60000);
			} else {
				initialUnit = 1;
				initialValue = QString::number(curMs / 1000);
			}
		}

		const auto valueField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Значение времени (напр. 500 или 30)"_q),
			initialValue));

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Единицы измерения"_q));

		const auto unitGroup = std::make_shared<Ui::RadiobuttonGroup>(initialUnit);
		const std::pair<int, QString> units[] = {
			{ 0, u"Миллисекунды (мс)"_q },
			{ 1, u"Секунды (сек)"_q },
			{ 2, u"Минуты (мин)"_q },
			{ 3, u"Часы (ч)"_q },
		};
		for (const auto &[uVal, uLabel] : units) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				unitGroup,
				uVal,
				uLabel,
				st::autolockButton));
		}

		auto resolveTargetId = [=]() -> int64 {
			bool ok = false;
			const int64 parsed = peerIdField->getLastText().trimmed().toLongLong(&ok);
			return (ok && parsed != 0) ? parsed : int64(0);
		};

		auto reopenBox = [=] {
			if (weakBox) {
				weakBox->closeBox();
			}
			if (const auto ctrl = weakCtrl.get()) {
				ShowAutoDeleteTimerBox(ctrl, nullptr);
			}
		};

		Ui::AddSkip(container);
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Применить таймер к этому чату"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const int64 did = resolveTargetId();
			if (did == 0) {
				if (const auto ctrl = weakCtrl.get()) {
					ctrl->showToast(u"Укажите корректный ID чата или откройте нужный чат"_q);
				}
				return;
			}
			auto rawNum = valueField->getLastText().trimmed();
			rawNum.replace(',', '.');
			bool ok = false;
			const double num = rawNum.toDouble(&ok);
			if (!ok || !std::isfinite(num) || num <= 0.0) {
				if (const auto ctrl = weakCtrl.get()) {
					ctrl->showToast(u"Введите положительное число"_q);
				}
				return;
			}
			const int u = unitGroup->current();
			const double mult = (u == 0) ? 1.0 : (u == 1) ? 1000.0 : (u == 2) ? 60000.0 : 3600000.0;
			const double rawMs = num * mult;
			const double clampedMs = std::isfinite(rawMs) ? std::clamp(rawMs, 50.0, 604800000.0) : 604800000.0;
			const int64 ms = static_cast<int64>(std::llround(clampedMs));
			SetAutoDeleteOutgoingMs(did, ms);
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(u"Таймер автоудаления задан: %1"_q.arg(FormatDurationMs(ms)));
			}
			reopenBox();
		});

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Быстрые пресеты"_q));
		const std::pair<QString, int64> presets[] = {
			{ u"200 мс"_q, 200 },
			{ u"500 мс"_q, 500 },
			{ u"5 сек"_q, 5000 },
			{ u"30 сек"_q, 30000 },
			{ u"5 мин"_q, 300000 },
			{ u"1 ч"_q, 3600000 },
		};
		for (const auto &[pLabel, pMs] : presets) {
			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Установить %1"_q.arg(pLabel)),
				st::infoProfileButton))->setClickedCallback([=] {
				const int64 did = resolveTargetId();
				if (did == 0) {
					if (const auto ctrl = weakCtrl.get()) {
						ctrl->showToast(u"Укажите ID чата или откройте чат"_q);
					}
					return;
				}
				SetAutoDeleteOutgoingMs(did, pMs);
				if (const auto ctrl = weakCtrl.get()) {
					ctrl->showToast(u"Таймер автоудаления: %1"_q.arg(FormatDurationMs(pMs)));
				}
				reopenBox();
			});
		}

		std::map<int64, int64> merged;
		for (const auto &[id, sec] : AyuSettings::getInstance().autoDeleteOutgoingPeers()) {
			if (sec > 0) {
				merged[id] = int64(sec) * 1000;
			}
		}
		for (const auto &[id, ms] : AutoDelMsCache().peerMs) {
			if (ms > 0) {
				merged[id] = ms;
			}
		}

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(
			container,
			rpl::single(u"Активные таймеры (%1)"_q.arg(merged.size())));

		if (merged.empty()) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				container,
				rpl::single(u"Активных таймеров пока нет. Можно также писать .autodel 500ms / 10s / 5m / 1h в любом чате."_q),
				st::boxDividerLabel));
		} else {
			for (const auto &[id, ms] : merged) {
				const auto rowLabel = u"%1 — %2 (удалить)"_q.arg(
					FormatPeerDisplayName(id),
					FormatDurationMs(ms));
				container->add(object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(rowLabel),
					st::infoProfileButton))->setClickedCallback([=] {
					SetAutoDeleteOutgoingMs(id, 0);
					if (const auto ctrl = weakCtrl.get()) {
						ctrl->showToast(u"Таймер удалён для ID %1"_q.arg(id));
					}
					reopenBox();
				});
			}

			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Сбросить все таймеры"_q),
				st::infoBlockButton))->setClickedCallback([=] {
				ClearAllAutoDeleteOutgoingTimers();
				if (const auto ctrl = weakCtrl.get()) {
					ctrl->showToast(u"Все таймеры автоудаления сброшены"_q);
				}
				reopenBox();
			});
		}

		box->addButton(rpl::single(u"Закрыть"_q), [=] {
			if (weakBox) {
				weakBox->closeBox();
			}
		});
	}));
}

void ShowShadowIgnoreManagerBox(not_null<Window::SessionController*> controller) {
	const auto weakCtrl = base::make_weak(controller);
	PeerData *activePeer = controller->activeChatCurrent().peer();
	const int64 activeDialogId = (activePeer && !activePeer->isSelf())
		? getDialogIdFromPeer(activePeer)
		: int64(0);

	const auto &rawSet = AyuSettings::getInstance().shadowBanIds();
	std::vector<int64> ids(rawSet.begin(), rawSet.end());
	std::sort(ids.begin(), ids.end());

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Менеджер Теневого Игнора"_q));
		box->setWidth(st::boxWideWidth);

		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		auto reopenBox = [=] {
			if (weakBox) {
				weakBox->closeBox();
			}
			if (const auto ctrl = weakCtrl.get()) {
				ShowShadowIgnoreManagerBox(ctrl);
			}
		};

		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(
				u"Теневой игнор полностью скрывает сообщения выбранных пользователей и каналов локально без блокировки в Telegram.\nСейчас в списке: %1"_q
					.arg(ids.size())),
			st::boxLabel));

		if (activeDialogId != 0) {
			const bool alreadyBanned = AyuSettings::getInstance().isShadowBanned(activeDialogId);
			const auto btnText = alreadyBanned
				? u"Убрать текущий чат из игнора (%1)"_q.arg(FormatPeerDisplayName(activeDialogId))
				: u"Добавить текущий чат в игнор (%1)"_q.arg(FormatPeerDisplayName(activeDialogId));
			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(btnText),
				alreadyBanned ? st::infoBlockButton : st::infoProfileButton))->setClickedCallback([=] {
				if (alreadyBanned) {
					AyuSettings::getInstance().removeShadowBan(activeDialogId);
					if (const auto ctrl = weakCtrl.get()) {
						ctrl->showToast(u"Убрано из Теневого Игнора: %1"_q.arg(activeDialogId));
					}
				} else {
					AyuSettings::getInstance().addShadowBan(activeDialogId);
					if (const auto ctrl = weakCtrl.get()) {
						ctrl->showToast(u"Добавлено в Теневой Игнор: %1"_q.arg(activeDialogId));
					}
				}
				reopenBox();
			});
		}

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Добавить по ID"_q));

		const auto idField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"ID пользователя или канала (напр. 123456789)"_q)));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Добавить в Теневой Игнор"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			bool ok = false;
			const int64 parsedId = idField->getLastText().trimmed().toLongLong(&ok);
			if (!ok || parsedId == 0) {
				if (const auto ctrl = weakCtrl.get()) {
					ctrl->showToast(u"Введите корректный числовой ID"_q);
				}
				return;
			}
			AyuSettings::getInstance().addShadowBan(parsedId);
			if (const auto ctrl = weakCtrl.get()) {
				ctrl->showToast(u"Добавлено в Теневой Игнор: %1"_q.arg(parsedId));
			}
			reopenBox();
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(
			container,
			rpl::single(u"Список Теневого Игнора (%1)"_q.arg(ids.size())));

		if (ids.empty()) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				container,
				rpl::single(u"Список пуст. Вы можете добавить ID выше или выбрать «Теневой бан» в контекстном меню чата."_q),
				st::boxDividerLabel));
		} else {
			for (const int64 id : ids) {
				const auto rowText = u"%1 — убрать"_q.arg(FormatPeerDisplayName(id));
				container->add(object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(rowText),
					st::infoProfileButton))->setClickedCallback([=] {
					AyuSettings::getInstance().removeShadowBan(id);
					if (const auto ctrl = weakCtrl.get()) {
						ctrl->showToast(u"Убрано из Теневого Игнора: %1"_q.arg(id));
					}
					reopenBox();
				});
			}

			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Очистить весь список Теневого Игнора"_q),
				st::infoBlockButton))->setClickedCallback([=] {
				const auto ctrl = weakCtrl.get();
				if (!ctrl) {
					return;
				}
				ctrl->show(Ui::MakeConfirmBox({
					.text = u"Убрать всех пользователей и каналы (%1) из Теневого Игнора?"_q.arg(ids.size()),
					.confirmed = [=](Fn<void()> close) {
						close();
						const auto copy = AyuSettings::getInstance().shadowBanIds();
						for (const int64 id : copy) {
							AyuSettings::getInstance().removeShadowBan(id);
						}
						if (const auto c = weakCtrl.get()) {
							c->showToast(u"Список Теневого Игнора полностью очищен"_q);
						}
						reopenBox();
					},
					.confirmText = u"Очистить"_q,
					.cancelText = u"Отмена"_q,
				}));
			});
		}

		box->addButton(rpl::single(u"Закрыть"_q), [=] {
			if (weakBox) {
				weakBox->closeBox();
			}
		});
	}));
}

// ============================================================================
// Design Studio: Liquid Glass, 4K Wallpapers, Profile Banners, Profile
// Constructor + Multi-Templates (mt-profile-tpl://), Settings Tab Toggles,
// Mass Delete Own Messages (with Stop Pill + Log), and 5s Undo Delete Bar
// ============================================================================

namespace {

[[nodiscard]] QNetworkAccessManager &StudioNet() {
	static QPointer<QNetworkAccessManager> nam;
	if (!nam) {
		nam = new QNetworkAccessManager(QCoreApplication::instance());
	}
	return *nam;
}

[[nodiscard]] QString DesignConfigPath() {
	return cWorkingDir() + u"tdata/mediatok_design_studio.json"_q;
}

struct DesignStudioState {
	bool loaded = false;
	int liquidGlassMode = 0; // 0 = off, 1 = frosted, 2 = clear liquid glass
	QString liquidGlassTintHex;
	bool suppressCallRating = true;
	bool composerCharCounter = false;
	bool undoDeleteEnabled = true;
	QString globalWallpaperPath;
	std::map<int64, QString> peerWallpapers;
};

DesignStudioState &DesignState() {
	static DesignStudioState state;
	return state;
}

void EnsureDesignStateLoaded() {
	auto &s = DesignState();
	if (s.loaded) {
		return;
	}
	s.loaded = true;
	const auto obj = ReadJsonObject(DesignConfigPath());
	if (obj.contains(u"liquidGlassMode"_q)) {
		s.liquidGlassMode = std::clamp(obj.value(u"liquidGlassMode"_q).toInt(0), 0, 2);
	} else {
		const auto wave26 = ReadJsonObject(cWorkingDir() + u"tdata/mediatok_wave26_27.json"_q);
		s.liquidGlassMode = wave26.value(u"liquidGlassBar"_q).toBool(false) ? 1 : 0;
	}
	s.liquidGlassTintHex = obj.value(u"liquidGlassTintHex"_q).toString().trimmed();
	s.suppressCallRating = obj.value(u"suppressCallRating"_q).toBool(true);
	s.composerCharCounter = obj.value(u"composerCharCounter"_q).toBool(false);
	s.undoDeleteEnabled = obj.value(u"undoDeleteEnabled"_q).toBool(true);
	s.globalWallpaperPath = obj.value(u"globalWallpaperPath"_q).toString().trimmed();
	s.peerWallpapers.clear();
	const auto peersObj = obj.value(u"peerWallpapers"_q).toObject();
	for (auto it = peersObj.begin(); it != peersObj.end(); ++it) {
		bool ok = false;
		const int64 did = it.key().toLongLong(&ok);
		const auto p = it.value().toString().trimmed();
		if (ok && did != 0 && !p.isEmpty()) {
			s.peerWallpapers[did] = p;
		}
	}
}

void SaveDesignState() {
	EnsureDesignStateLoaded();
	const auto &s = DesignState();
	QJsonObject root;
	root.insert(u"liquidGlassMode"_q, s.liquidGlassMode);
	root.insert(u"liquidGlassTintHex"_q, s.liquidGlassTintHex);
	root.insert(u"suppressCallRating"_q, s.suppressCallRating);
	root.insert(u"composerCharCounter"_q, s.composerCharCounter);
	root.insert(u"undoDeleteEnabled"_q, s.undoDeleteEnabled);
	root.insert(u"globalWallpaperPath"_q, s.globalWallpaperPath);
	QJsonObject peersObj;
	for (const auto &[did, path] : s.peerWallpapers) {
		if (!path.isEmpty()) {
			peersObj.insert(QString::number(did), path);
		}
	}
	root.insert(u"peerWallpapers"_q, peersObj);
	WriteJsonAtomic(DesignConfigPath(), root);
}

[[nodiscard]] QString WallpapersDirPath() {
	return cWorkingDir() + u"tdata/MediaTok_Wallpapers"_q;
}

struct CachedWallpaperImage {
	QString path;
	qint64 mtime = 0;
	QImage full;
	QSize scaledFor;
	QImage scaled;
};

std::map<int64, CachedWallpaperImage> &WallpaperImageCache() {
	static std::map<int64, CachedWallpaperImage> cache;
	return cache;
}

} // namespace

int LiquidGlassStyleMode() {
	EnsureDesignStateLoaded();
	return DesignState().liquidGlassMode;
}

void SetLiquidGlassStyleMode(int mode) {
	EnsureDesignStateLoaded();
	const int clamped = std::clamp(mode, 0, 2);
	DesignState().liquidGlassMode = clamped;
	SaveDesignState();
	if (IsLiquidGlassBarEnabled() != (clamped > 0)) {
		SetLiquidGlassBarEnabled(clamped > 0);
	}
	RepaintAllTopLevelWidgets();
}

std::optional<QColor> LiquidGlassTintColor() {
	EnsureDesignStateLoaded();
	return ParseHexColorString(DesignState().liquidGlassTintHex);
}

void PaintLiquidGlassSurface(
		QPainter &p,
		const QRect &rect,
		const QColor &baseBg,
		bool drawBottomHairline) {
	const int mode = LiquidGlassStyleMode();
	if (mode <= 0 || rect.isEmpty()) {
		p.fillRect(rect, baseBg);
		return;
	}
	const bool isDark = (baseBg.red() * 299 + baseBg.green() * 587 + baseBg.blue() * 114) < 128000;
	QColor fillBg = baseBg;
	if (const auto tint = LiquidGlassTintColor()) {
		const double ratio = (mode == 2) ? 0.24 : 0.14;
		fillBg = QColor(
			int(baseBg.red() * (1.0 - ratio) + tint->red() * ratio),
			int(baseBg.green() * (1.0 - ratio) + tint->green() * ratio),
			int(baseBg.blue() * (1.0 - ratio) + tint->blue() * ratio),
			255);
	}
	p.fillRect(rect, fillBg);

	QLinearGradient grad(rect.left(), rect.top(), rect.left(), rect.bottom());
	if (mode == 2) {
		// Clear Liquid Glass specular refraction layer
		if (isDark) {
			grad.setColorAt(0.0, QColor(255, 255, 255, 42));
			grad.setColorAt(0.32, QColor(255, 255, 255, 16));
			grad.setColorAt(0.72, QColor(255, 255, 255, 6));
			grad.setColorAt(1.0, QColor(0, 0, 0, 26));
		} else {
			grad.setColorAt(0.0, QColor(255, 255, 255, 165));
			grad.setColorAt(0.38, QColor(255, 255, 255, 84));
			grad.setColorAt(0.75, QColor(255, 255, 255, 32));
			grad.setColorAt(1.0, QColor(0, 0, 0, 14));
		}
		p.fillRect(rect, grad);
		p.fillRect(
			rect.x(),
			rect.y(),
			rect.width(),
			1,
			isDark ? QColor(255, 255, 255, 56) : QColor(255, 255, 255, 190));
	} else {
		// Frosted Liquid Glass
		if (isDark) {
			grad.setColorAt(0.0, QColor(255, 255, 255, 22));
			grad.setColorAt(0.55, QColor(255, 255, 255, 8));
			grad.setColorAt(1.0, QColor(0, 0, 0, 20));
		} else {
			grad.setColorAt(0.0, QColor(255, 255, 255, 102));
			grad.setColorAt(0.6, QColor(255, 255, 255, 44));
			grad.setColorAt(1.0, QColor(0, 0, 0, 10));
		}
		p.fillRect(rect, grad);
	}
	if (drawBottomHairline) {
		p.fillRect(
			rect.x(),
			rect.bottom(),
			rect.width(),
			1,
			isDark ? QColor(255, 255, 255, (mode == 2 ? 48 : 34)) : QColor(0, 0, 0, 24));
	}
}

bool HasUncompressed4kWallpaper(PeerData *peer) {
	EnsureDesignStateLoaded();
	const auto &s = DesignState();
	if (peer) {
		const auto it = s.peerWallpapers.find(VisualDialogId(peer));
		if (it != s.peerWallpapers.end() && QFileInfo::exists(it->second)) {
			return true;
		}
	}
	return !s.globalWallpaperPath.isEmpty() && QFileInfo::exists(s.globalWallpaperPath);
}

QImage Uncompressed4kWallpaperForSize(QSize targetSize, PeerData *peer) {
	if (targetSize.width() <= 0 || targetSize.height() <= 0) {
		return {};
	}
	EnsureDesignStateLoaded();
	const auto &s = DesignState();
	int64 cacheKey = 0;
	QString path;
	if (peer) {
		const int64 did = VisualDialogId(peer);
		const auto it = s.peerWallpapers.find(did);
		if (it != s.peerWallpapers.end() && QFileInfo::exists(it->second)) {
			cacheKey = did;
			path = it->second;
		}
	}
	if (path.isEmpty() && !s.globalWallpaperPath.isEmpty() && QFileInfo::exists(s.globalWallpaperPath)) {
		cacheKey = 0;
		path = s.globalWallpaperPath;
	}
	if (path.isEmpty()) {
		return {};
	}
	const QFileInfo fi(path);
	const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
	auto &entry = WallpaperImageCache()[cacheKey];
	if (entry.path != path || entry.mtime != mtime || entry.full.isNull()) {
		QImageReader reader(path);
		reader.setAutoTransform(true);
		QImage raw = reader.read();
		if (raw.isNull() || raw.width() <= 0 || raw.height() <= 0) {
			return {};
		}
		entry.path = path;
		entry.mtime = mtime;
		entry.full = raw.convertToFormat(QImage::Format_ARGB32_Premultiplied);
		entry.scaled = QImage();
		entry.scaledFor = QSize();
	}
	const int dpr = std::max(1, style::DevicePixelRatio());
	const QSize physSize(targetSize.width() * dpr, targetSize.height() * dpr);
	if (entry.scaledFor != physSize || entry.scaled.isNull()) {
		const double sw = double(entry.full.width());
		const double sh = double(entry.full.height());
		const double scale = std::max(
			double(physSize.width()) / sw,
			double(physSize.height()) / sh);
		const double cropW = std::min(sw, double(physSize.width()) / scale);
		const double cropH = std::min(sh, double(physSize.height()) / scale);
		const QRect cropRect(
			int((sw - cropW) * 0.5),
			int((sh - cropH) * 0.5),
			std::max(1, int(std::round(cropW))),
			std::max(1, int(std::round(cropH))));
		QImage cropped = entry.full.copy(cropRect).scaled(
			physSize,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
		cropped.setDevicePixelRatio(dpr);
		entry.scaledFor = physSize;
		entry.scaled = std::move(cropped);
	}
	return entry.scaled;
}

QString Wallpaper4kSummary() {
	EnsureDesignStateLoaded();
	const auto &s = DesignState();
	const bool hasGlobal = !s.globalWallpaperPath.isEmpty() && QFileInfo::exists(s.globalWallpaperPath);
	int peerCount = 0;
	for (const auto &[did, path] : s.peerWallpapers) {
		if (QFileInfo::exists(path)) {
			++peerCount;
		}
	}
	if (hasGlobal && peerCount > 0) {
		return u"4K активны (+%1 чатов)"_q.arg(peerCount);
	}
	if (hasGlobal) {
		return u"4K глобальные"_q;
	}
	if (peerCount > 0) {
		return u"%1 чатов"_q.arg(peerCount);
	}
	return u"Стандарт"_q;
}

void ShowWallpaper4kStudioBox(
		not_null<Window::SessionController*> controller,
		PeerData *peer) {
	EnsureDesignStateLoaded();
	const auto weakCtrl = base::make_weak(controller);
	PeerData *targetPeer = peer ? peer : controller->activeChatCurrent().peer();
	const int64 activeDid = targetPeer ? VisualDialogId(targetPeer) : int64(0);
	const QString activeName = targetPeer ? targetPeer->name() : QString();

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Несжатые 4K обои чатов"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		auto statusText = [=] {
			EnsureDesignStateLoaded();
			const auto &s = DesignState();
			QString globalInfo = u"не заданы (используются стандартные из Telegram)"_q;
			if (!s.globalWallpaperPath.isEmpty() && QFileInfo::exists(s.globalWallpaperPath)) {
				QImageReader r(s.globalWallpaperPath);
				const auto sz = r.size();
				globalInfo = sz.isValid()
					? u"установлены (%1x%2 без сжатия)"_q.arg(sz.width()).arg(sz.height())
					: u"установлены"_q;
			}
			QString chatInfo;
			if (activeDid != 0) {
				const auto it = s.peerWallpapers.find(activeDid);
				if (it != s.peerWallpapers.end() && QFileInfo::exists(it->second)) {
					QImageReader r(it->second);
					const auto sz = r.size();
					chatInfo = u"\nОбои для «%1»: %2x%3"_q.arg(activeName).arg(sz.width()).arg(sz.height());
				}
			}
			return u"Глобальные 4K обои: %1%2\nЛокальный рендер до 3840px без пережатия серверами Telegram и без белого экрана."_q
				.arg(globalInfo, chatInfo);
		};
		const auto statusVar = std::make_shared<rpl::variable<QString>>(statusText());
		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			statusVar->value(),
			st::boxLabel));

		auto pickAndSaveWallpaper = [=](int64 forDialogId) {
			if (!weakBox) return;
			FileDialog::GetOpenPath(
				weakBox.data(),
				forDialogId == 0
					? u"Выберите 4K фото/обои для всех чатов (PNG/JPG/WEBP)"_q
					: u"Выберите 4K обои для чата «%1»"_q.arg(activeName),
				FileDialog::ImagesFilter(),
				[=](FileDialog::OpenResult &&res) {
					if (res.paths.isEmpty()) return;
					QImageReader reader(res.paths.front());
					reader.setAutoTransform(true);
					QImage img = reader.read();
					if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
						if (const auto c = weakCtrl.get()) {
							c->showToast(u"Не удалось открыть изображение"_q);
						}
						return;
					}
					if (std::max(img.width(), img.height()) > 3840) {
						img = img.scaled(3840, 3840, Qt::KeepAspectRatio, Qt::SmoothTransformation);
					}
					QDir().mkpath(WallpapersDirPath());
					const QString dstPath = (forDialogId == 0)
						? (WallpapersDirPath() + u"/global_4k.png"_q)
						: (WallpapersDirPath() + u"/peer_%1_4k.png"_q.arg(forDialogId));
					QSaveFile sf(dstPath);
					if (!sf.open(QIODevice::WriteOnly) || !img.save(&sf, "PNG") || !sf.commit()) {
						sf.cancelWriting();
						if (const auto c = weakCtrl.get()) {
							c->showToast(u"Не удалось сохранить 4K обои на диск"_q);
						}
						return;
					}
					EnsureDesignStateLoaded();
					if (forDialogId == 0) {
						DesignState().globalWallpaperPath = dstPath;
					} else {
						DesignState().peerWallpapers[forDialogId] = dstPath;
					}
					WallpaperImageCache().erase(forDialogId);
					SaveDesignState();
					RepaintAllTopLevelWidgets();
					if (weakBox) {
						*statusVar = statusText();
					}
					if (const auto c = weakCtrl.get()) {
						c->showToast(u"4K обои применены (%1x%2)"_q.arg(img.width()).arg(img.height()));
					}
				});
		};

		Ui::AddSkip(container);
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать глобальные 4K обои для всех чатов..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			pickAndSaveWallpaper(0);
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Сбросить глобальные 4K обои"_q),
			st::infoBlockButton))->setClickedCallback([=] {
			EnsureDesignStateLoaded();
			if (!DesignState().globalWallpaperPath.isEmpty()) {
				QFile::remove(DesignState().globalWallpaperPath);
				DesignState().globalWallpaperPath.clear();
			}
			WallpaperImageCache().erase(0);
			SaveDesignState();
			RepaintAllTopLevelWidgets();
			if (weakBox) *statusVar = statusText();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Глобальные 4K обои отключены"_q);
			}
		});

		if (activeDid != 0) {
			Ui::AddSkip(container);
			Ui::AddDivider(container);
			Ui::AddSkip(container);
			Ui::AddSubsectionTitle(container, rpl::single(u"Индивидуальные 4K обои для «%1»"_q.arg(activeName)));
			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Выбрать 4K обои только для этого чата..."_q),
				st::infoProfileButton))->setClickedCallback([=] {
				pickAndSaveWallpaper(activeDid);
			});
			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Убрать отдельные 4K обои у этого чата"_q),
				st::infoBlockButton))->setClickedCallback([=] {
				EnsureDesignStateLoaded();
				const auto it = DesignState().peerWallpapers.find(activeDid);
				if (it != DesignState().peerWallpapers.end()) {
					QFile::remove(it->second);
					DesignState().peerWallpapers.erase(it);
				}
				WallpaperImageCache().erase(activeDid);
				SaveDesignState();
				RepaintAllTopLevelWidgets();
				if (weakBox) *statusVar = statusText();
				if (const auto c = weakCtrl.get()) {
					c->showToast(u"Отдельные 4K обои чата сброшены"_q);
				}
			});
		}

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

bool SuppressCallRatingPrompt() {
	EnsureDesignStateLoaded();
	return DesignState().suppressCallRating;
}

void SetSuppressCallRatingPrompt(bool suppress) {
	EnsureDesignStateLoaded();
	DesignState().suppressCallRating = suppress;
	SaveDesignState();
}

bool ComposerCharCounterEnabled() {
	EnsureDesignStateLoaded();
	return DesignState().composerCharCounter;
}

void SetComposerCharCounterEnabled(bool enabled) {
	EnsureDesignStateLoaded();
	DesignState().composerCharCounter = enabled;
	SaveDesignState();
	RepaintAllTopLevelWidgets();
}

void ClearBannersRuntimeCache();

void ShowDesignStudioBox(not_null<Window::SessionController*> controller) {
	EnsureDesignStateLoaded();
	static bool kPurgerRegistered = false;
	if (!kPurgerRegistered) {
		kPurgerRegistered = true;
		RegisterAestheticsCachePurger([] {
			WallpaperImageCache().clear();
			ClearBannersRuntimeCache();
		});
	}
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Дизайн MediaTok"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		Ui::AddSubsectionTitle(container, rpl::single(u"Режим Liquid Glass (верхний бар чата и аудиоплеер)"_q));
		const auto glassGroup = std::make_shared<Ui::RadiobuttonGroup>(LiquidGlassStyleMode());
		const std::pair<int, QString> glassModes[] = {
			{ 0, u"Стандартный сплошной фон"_q },
			{ 1, u"Матовое стекло Liquid Glass"_q },
			{ 2, u"Прозрачный режим Liquid Glass (с бликом преломления)"_q },
		};
		for (const auto &[val, label] : glassModes) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				glassGroup,
				val,
				label,
				st::autolockButton));
		}
		glassGroup->setChangedCallback([=](int value) {
			SetLiquidGlassStyleMode(value);
			if (const auto c = weakCtrl.get()) {
				c->showToast(value == 2
					? u"Прозрачный режим Liquid Glass включён (верхний бар + аудиоплеер)"_q
					: value == 1
					? u"Матовое стекло Liquid Glass включено"_q
					: u"Liquid Glass выключен"_q);
			}
		});

		const auto tintField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"#HEX оттенок стекла Liquid Glass (пусто = из темы)"_q),
			DesignState().liquidGlassTintHex));
		const QPointer<Ui::InputField> weakTint = tintField;
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Применить #HEX оттенок Liquid Glass"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const auto raw = weakTint ? weakTint->getLastText().trimmed() : QString();
			if (!raw.isEmpty() && !ParseHexColorString(raw)) {
				if (const auto c = weakCtrl.get()) {
					c->showToast(u"Укажите корректный #HEX (например #38BDF8) или оставьте пустым"_q);
				}
				return;
			}
			EnsureDesignStateLoaded();
			DesignState().liquidGlassTintHex = raw;
			SaveDesignState();
			RepaintAllTopLevelWidgets();
			if (const auto c = weakCtrl.get()) {
				c->showToast(raw.isEmpty()
					? u"Оттенок Liquid Glass сброшен к цвету темы"_q
					: u"Оттенок Liquid Glass применён: %1"_q.arg(raw));
			}
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Обои, OKLCH-эстетика, галочки и элементы интерфейса"_q));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Chat Aesthetics Studio: бабблы OKLCH, Mesh-обои и mt-theme:// (%1)"_q.arg(ActiveBubbleAestheticsSummary())),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowChatAestheticsStudioBox(c);
			}
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Несжатые 4K обои чатов (%1)"_q.arg(Wallpaper4kSummary())),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowWallpaper4kStudioBox(c);
			}
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Стиль галочек прочтения (%1)"_q.arg(CheckmarkStyleSummary())),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowCheckmarkStudioBox(c);
			}
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Конструктор профиля и свои шаблоны (%1)"_q.arg(ProfileConstructorSummary())),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowProfileConstructorBox(c);
			}
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Пункты главного меню Настроек (%1)"_q.arg(SettingsTabTogglesSummary())),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowSettingsTabTogglesBox(c);
			}
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Иконки разделов настроек"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowSectionIconStudioBox(c);
			}
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Меню профиля, компактное подменю и очистка кэша ОЗУ"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowProfileMenuAndRamBox(c);
			}
		});

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

// ============================================================================
// 4K Profile Banner (Own & Other Profiles)
// ============================================================================

namespace {

[[nodiscard]] QString BannersDirPath() {
	return cWorkingDir() + u"tdata/MediaTok_Banners"_q;
}

[[nodiscard]] QString BannersConfigPath() {
	return BannersDirPath() + u"/config.json"_q;
}

struct BannerCacheEntry {
	qint64 mtime = 0;
	int cropMode = 0;
	QImage full;
	QSize scaledSize;
	QImage scaled;
};

struct BannersMetaState {
	bool loaded = false;
	std::map<int64, int> cropModes;
	std::map<int64, QString> downloadingUrls;
	std::set<int64> checkedRemoteIds;
	std::map<int64, BannerCacheEntry> cache;
};

BannersMetaState &BannersState() {
	static BannersMetaState state;
	return state;
}

void EnsureBannersMetaLoaded() {
	auto &s = BannersState();
	if (s.loaded) return;
	s.loaded = true;
	const auto obj = ReadJsonObject(BannersConfigPath());
	const auto crops = obj.value(u"cropModes"_q).toObject();
	for (auto it = crops.begin(); it != crops.end(); ++it) {
		bool ok = false;
		const int64 did = it.key().toLongLong(&ok);
		if (ok && did != 0) {
			s.cropModes[did] = std::clamp(it.value().toInt(0), 0, 2);
		}
	}
}

void SaveBannersMeta() {
	EnsureBannersMetaLoaded();
	QJsonObject crops;
	for (const auto &[did, mode] : BannersState().cropModes) {
		if (mode != 0) {
			crops.insert(QString::number(did), mode);
		}
	}
	QJsonObject root;
	root.insert(u"cropModes"_q, crops);
	WriteJsonAtomic(BannersConfigPath(), root);
}

[[nodiscard]] bool IsAllowedBannerDownloadUrl(const QString &raw) {
	const QUrl u(raw.trimmed());
	if (!u.isValid() || u.scheme().toLower() != u"https"_q || !u.userInfo().isEmpty()) {
		return false;
	}
	const auto h = u.host().toLower();
	return h == u"files.catbox.moe"_q
		|| h == u"litter.catbox.moe"_q
		|| h == u"qu.ax"_q
		|| h.endsWith(u".qu.ax"_q)
		|| h == u"mediatok-ota.existentialconflicts.workers.dev"_q;
}

} // namespace

void ClearBannersRuntimeCache() {
	BannersState().cache.clear();
}

QString VisualBannerFilePath(int64 dialogId) {
	return BannersDirPath() + u"/banner_%1.jpg"_q.arg(dialogId);
}

int VisualBannerCropMode(int64 dialogId) {
	EnsureBannersMetaLoaded();
	const auto it = BannersState().cropModes.find(dialogId);
	return (it != BannersState().cropModes.end()) ? it->second : 0;
}

void SetVisualBannerCropMode(int64 dialogId, int cropMode) {
	EnsureBannersMetaLoaded();
	auto &s = BannersState();
	s.cropModes[dialogId] = std::clamp(cropMode, 0, 2);
	s.cache.erase(dialogId);
	SaveBannersMeta();
	RepaintAllTopLevelWidgets();
}

bool HasVisualBanner4k(not_null<const PeerData*> peer) {
	const int64 did = VisualDialogId(peer);
	if (did == 0) return false;
	if (QFileInfo::exists(VisualBannerFilePath(did))) {
		return true;
	}
	auto &checked = BannersState().checkedRemoteIds;
	if (checked.insert(did).second) {
		const auto merged = LoadMergedSyncProfilePayload(did);
		const auto remoteUrl = merged.value(u"bannerUrl"_q).toString().trimmed();
		if (IsAllowedBannerDownloadUrl(remoteUrl)) {
			ApplyRemoteBannerUrlForPeer(const_cast<PeerData*>(peer.get()), remoteUrl);
		}
	}
	return false;
}

QImage VisualBanner4kImage(not_null<const PeerData*> peer, QSize targetSize) {
	if (targetSize.width() <= 0 || targetSize.height() <= 0) {
		return {};
	}
	const int64 did = VisualDialogId(peer);
	const auto path = VisualBannerFilePath(did);
	if (!QFileInfo::exists(path)) {
		return {};
	}
	EnsureBannersMetaLoaded();
	const QFileInfo fi(path);
	const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
	const int cropMode = VisualBannerCropMode(did);
	auto &entry = BannersState().cache[did];
	if (entry.mtime != mtime || entry.cropMode != cropMode || entry.full.isNull()) {
		QImageReader reader(path);
		reader.setAutoTransform(true);
		QImage img = reader.read();
		if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
			return {};
		}
		entry.mtime = mtime;
		entry.cropMode = cropMode;
		entry.full = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
		entry.scaled = QImage();
		entry.scaledSize = QSize();
	}
	const int dpr = std::max(1, style::DevicePixelRatio());
	const QSize phys(targetSize.width() * dpr, targetSize.height() * dpr);
	if (entry.scaledSize != phys || entry.scaled.isNull()) {
		QImage canvas(phys, QImage::Format_ARGB32_Premultiplied);
		canvas.fill(QColor(18, 19, 23));
		{
			QPainter p(&canvas);
			p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform, true);
			const double sw = double(entry.full.width());
			const double sh = double(entry.full.height());
			if (cropMode == 2) {
				// Blur-fit mode for tall portrait artwork
				QImage blurredBg = entry.full.scaled(
					QSize(std::max(16, phys.width() / 12), std::max(16, phys.height() / 12)),
					Qt::IgnoreAspectRatio,
					Qt::SmoothTransformation
				).scaled(phys, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
				p.drawImage(QRect(QPoint(), phys), blurredBg);
				p.fillRect(QRect(QPoint(), phys), QColor(0, 0, 0, 95));
				const double fitScale = std::min(double(phys.width()) / sw, double(phys.height()) / sh);
				const double dw = sw * fitScale;
				const double dh = sh * fitScale;
				p.drawImage(
					QRectF((phys.width() - dw) * 0.5, (phys.height() - dh) * 0.5, dw, dh),
					entry.full);
			} else {
				const double fillScale = std::max(double(phys.width()) / sw, double(phys.height()) / sh);
				const double cropW = std::min(sw, double(phys.width()) / fillScale);
				const double cropH = std::min(sh, double(phys.height()) / fillScale);
				const double cropX = (sw - cropW) * 0.5;
				const double cropY = (cropMode == 1)
					? std::min(sh - cropH, sh * 0.08) // Top / portrait face focus
					: ((sh - cropH) * 0.5); // Center crop
				p.drawImage(
					QRectF(0, 0, phys.width(), phys.height()),
					entry.full,
					QRectF(cropX, std::max(0.0, cropY), cropW, cropH));
			}
			// Readable subtle top + bottom scrim so white text/icons stay crisp
			QLinearGradient scrim(0, 0, 0, phys.height());
			scrim.setColorAt(0.0, QColor(0, 0, 0, 96));
			scrim.setColorAt(0.45, QColor(0, 0, 0, 38));
			scrim.setColorAt(1.0, QColor(0, 0, 0, 128));
			p.fillRect(QRect(QPoint(), phys), scrim);
		}
		canvas.setDevicePixelRatio(dpr);
		entry.scaledSize = phys;
		entry.scaled = std::move(canvas);
	}
	return entry.scaled;
}

QString SaveVisualBanner4kFile(
		const QString &sourcePath,
		int64 dialogId,
		QSize *outDimensions,
		QString *outError) {
	QImageReader reader(sourcePath);
	reader.setAutoTransform(true);
	QImage img = reader.read();
	if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
		if (outError) {
			*outError = u"Не удалось прочитать изображение баннера"_q;
		}
		return {};
	}
	if (std::max(img.width(), img.height()) > 3840) {
		img = img.scaled(3840, 3840, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	}
	if (outDimensions) {
		*outDimensions = img.size();
	}
	QDir().mkpath(BannersDirPath());
	const auto dst = VisualBannerFilePath(dialogId);
	QSaveFile sf(dst);
	if (!sf.open(QIODevice::WriteOnly) || !img.save(&sf, "JPG", 95) || !sf.commit()) {
		sf.cancelWriting();
		if (outError) {
			*outError = u"Ошибка записи 4K баннера на диск"_q;
		}
		return {};
	}
	BannersState().cache.erase(dialogId);
	BannersState().checkedRemoteIds.erase(dialogId);
	RepaintAllTopLevelWidgets();
	return dst;
}

void ClearVisualBanner4k(not_null<PeerData*> peer) {
	const int64 did = VisualDialogId(peer);
	QFile::remove(VisualBannerFilePath(did));
	BannersState().cache.erase(did);
	BannersState().checkedRemoteIds.insert(did);
	if (peer->isSelf()) {
		QJsonObject delta;
		delta.insert(u"bannerUrl"_q, QString());
		PublishMergedProfileToCloudAsync(did, delta, "MediaTok/BannerSync-v2");
	}
	peer->session().changes().peerUpdated(peer, Data::PeerUpdate::Flag::FullInfo);
	RepaintAllTopLevelWidgets();
}

void ApplyRemoteBannerUrlForPeer(not_null<PeerData*> peer, const QString &bannerUrl) {
	const auto clean = bannerUrl.trimmed();
	if (!IsAllowedBannerDownloadUrl(clean)) {
		return;
	}
	const int64 did = VisualDialogId(peer);
	auto &dlMap = BannersState().downloadingUrls;
	if (dlMap[did] == clean) {
		return;
	}
	dlMap[did] = clean;
	const auto weakSession = base::make_weak(&peer->session());
	const auto peerId = peer->id;
	QNetworkRequest req{ QUrl(clean) };
	req.setHeader(QNetworkRequest::UserAgentHeader, u"MediaTok/4KBanner"_q);
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	req.setTransferTimeout(25000);
	QPointer<QNetworkReply> reply = StudioNet().get(req);
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		if (!reply) return;
		const auto err = reply->error();
		const auto bytes = reply->readAll();
		reply->deleteLater();
		if (err != QNetworkReply::NoError || bytes.isEmpty() || bytes.size() > 18 * 1024 * 1024) {
			return;
		}
		QImage img;
		if (!img.loadFromData(bytes) || img.width() <= 0 || img.height() <= 0) {
			return;
		}
		QDir().mkpath(BannersDirPath());
		const auto dst = VisualBannerFilePath(did);
		QSaveFile sf(dst);
		if (sf.open(QIODevice::WriteOnly) && img.save(&sf, "JPG", 94) && sf.commit()) {
			BannersState().cache.erase(did);
			if (const auto s = weakSession.get()) {
				if (const auto loaded = s->data().peerLoaded(peerId)) {
					s->changes().peerUpdated(loaded, Data::PeerUpdate::Flag::FullInfo);
				}
			}
			RepaintAllTopLevelWidgets();
		} else {
			sf.cancelWriting();
		}
	});
}

// ============================================================================
// Full Profile Constructor + Multi-Templates (mt-profile-tpl://) & Settings Tab
// ============================================================================

namespace {

[[nodiscard]] QString ProfileVisibilityConfigPath() {
	return cWorkingDir() + u"tdata/mediatok_profile_visibility.json"_q;
}

struct ProfileTemplateEntry {
	QString id;
	QString name;
	std::set<QString> hiddenKeys;
	bool enabled = false;
};

struct ProfileCatalogItem {
	const char *key;
	const char *category;
	const char *title;
	bool ownOnly = false;
	bool otherOnly = false;
};

const std::vector<ProfileCatalogItem> &ProfileElementCatalog() {
	static const std::vector<ProfileCatalogItem> kItems = {
		// Верхняя панель и шапка профиля
		{ "top_back", "Шапка и верхние кнопки", "Кнопка Назад / Закрыть в шапке", false, false },
		{ "top_qr", "Шапка и верхние кнопки", "Кнопка QR-кода", false, false },
		{ "top_search", "Шапка и верхние кнопки", "Кнопка поиска (лупа) во вкладках", false, false },
		{ "top_more", "Шапка и верхние кнопки", "Кнопка меню (три точки)", false, false },
		{ "top_avatar", "Шапка и верхние кнопки", "Аватарка профиля в шапке", false, false },
		{ "top_badge", "Шапка и верхние кнопки", "Премиум-статус / бейдж верификации возле ника", false, false },
		{ "top_rating", "Шапка и верхние кнопки", "Рейтинг звёзд возле статуса", false, false },
		{ "top_status", "Шапка и верхние кнопки", "Статус «в сети / был(а) недавно»", false, false },
		{ "top_floating_gifts", "Шапка и верхние кнопки", "Летящие коллекционные NFT-подарки на фоне шапки", false, false },
		{ "top_music_pill", "Шапка и верхние кнопки", "Плашка музыки профиля под кнопками", false, false },
		{ "top_balance_pill", "Шапка и верхние кнопки", "Плашка баланса / кошелька в шапке", false, false },

		// Кнопки быстрых действий под аватаром
		{ "act_set_photo", "Кнопки действий под аватаром", "Кнопка «Изменить фото» (в моём профиле)", true, false },
		{ "act_post_story", "Кнопки действий под аватаром", "Кнопка «Опубликовать историю» (+)", false, false },
		{ "act_edit_info", "Кнопки действий под аватаром", "Кнопка «Изменить» (в моём профиле)", true, false },
		{ "act_message", "Кнопки действий под аватаром", "Кнопка «Написать»", false, true },
		{ "act_my_messages", "Кнопки действий под аватаром", "Кнопка «Мои сообщения»", true, false },
		{ "act_mute", "Кнопки действий под аватаром", "Кнопка «Звук / Уведомления»", false, true },
		{ "act_call", "Кнопки действий под аватаром", "Кнопка «Звонок»", false, true },
		{ "act_gift", "Кнопки действий под аватаром", "Кнопка «Отправить подарок»", false, true },
		{ "act_discuss", "Кнопки действий под аватаром", "Кнопка «Обсудить / Канал»", false, true },
		{ "act_manage", "Кнопки действий под аватаром", "Кнопка «Управление»", false, false },
		{ "act_livestream", "Кнопки действий под аватаром", "Кнопка «Видеочат / Трансляция»", false, true },
		{ "act_leave", "Кнопки действий под аватаром", "Кнопка «Покинуть группу/канал»", false, true },

		// Информационные строки профиля
		{ "row_phone", "Строки информации о профиле", "Номер телефона", false, false },
		{ "row_bio", "Строки информации о профиле", "О себе / Описание", false, false },
		{ "row_username", "Строки информации о профиле", "Имя пользователя (@username / ссылка)", false, false },
		{ "row_birthday", "Строки информации о профиле", "День рождения", false, false },
		{ "row_personal_channel", "Строки информации о профиле", "Личный канал в профиле", false, false },
		{ "row_business_hours", "Строки информации о профиле", "Часы работы (Telegram Бизнес)", false, false },
		{ "row_business_location", "Строки информации о профиле", "Адрес / Геолокация", false, false },
		{ "row_note", "Строки информации о профиле", "Заметка о контакте", false, true },
		{ "row_id_dc", "Строки информации о профиле", "ID пользователя и Дата-центр (DC)", false, false },
		{ "row_reg_date", "Строки информации о профиле", "Кнопка даты регистрации аккаунта", false, false },
		{ "row_integrations", "Строки информации о профиле", "Интеграции профиля MediaTok (Steam, SoundCloud, VK...)", false, false },

		// Разделы и вкладки медиа/подарков/историй
		{ "sec_gifts", "Разделы и вкладки профиля", "Раздел и вкладка «Подарки»", false, false },
		{ "sec_stories", "Разделы и вкладки профиля", "Раздел и вкладка «Все истории»", false, false },
		{ "sec_story_archive", "Разделы и вкладки профиля", "Раздел «Архив историй»", true, false },
		{ "sec_story_albums", "Разделы и вкладки профиля", "Панель альбомов историй («Добавить альбом»)", true, false },
		{ "sec_saved_music", "Разделы и вкладки профиля", "Вкладка «Музыка / Сохранённое»", false, false },
		{ "sec_common_groups", "Разделы и вкладки профиля", "Вкладка «Общие группы»", false, true },
		{ "sec_similar_channels", "Разделы и вкладки профиля", "Вкладка «Похожие каналы»", false, true },

		// Нижние кнопки управления контактом
		{ "bot_search_my_msgs", "Нижние действия в профиле", "Строка «Мои сообщения в чате»", false, false },
		{ "bot_share_contact", "Нижние действия в профиле", "Кнопка «Поделиться контактом»", false, true },
		{ "bot_mediatok_note", "Нижние действия в профиле", "Кнопка «Личная заметка MediaTok»", false, true },
		{ "bot_edit_contact", "Нижние действия в профиле", "Кнопка «Изменить контакт»", false, true },
		{ "bot_delete_contact", "Нижние действия в профиле", "Кнопка «Удалить контакт»", false, true },
		{ "bot_block_user", "Нижние действия в профиле", "Кнопка «Заблокировать»", false, true },
		{ "bot_report", "Нижние действия в профиле", "Кнопка «Пожаловаться»", false, true },
	};
	return kItems;
}

struct SettingsRowCatalogItem {
	const char *key;
	const char *title;
};

const std::vector<SettingsRowCatalogItem> &SettingsRowsCatalog() {
	static const std::vector<SettingsRowCatalogItem> kRows = {
		{ "cover", "Шапка профиля в Настройках (аватар, имя, ID, @username)" },
		{ "my_account", "Мой профиль" },
		{ "notifications", "Уведомления и звуки" },
		{ "privacy", "Конфиденциальность" },
		{ "chat_settings", "Настройки чатов (Оформление)" },
		{ "folders", "Папки с чатами" },
		{ "advanced", "Продвинутые настройки (Данные и память)" },
		{ "devices", "Устройства и Звонки" },
		{ "power_saving", "Энергосбережение" },
		{ "language", "Язык" },
		{ "interface_scale", "Масштаб интерфейса" },
		{ "premium", "Telegram Premium" },
		{ "stars", "Мои звёзды" },
		{ "ton", "Мой TON (Кошелёк)" },
		{ "business", "Telegram для бизнеса" },
		{ "send_gift", "Отправить подарок" },
		{ "faq", "Вопросы о Telegram" },
		{ "features", "Возможности Telegram" },
		{ "ask_question", "Задать вопрос" },
	};
	return kRows;
}

struct ProfileVisibilityState {
	bool loaded = false;
	bool tempReveal = false;
	std::set<QString> directHidden;
	std::vector<ProfileTemplateEntry> templates;
	std::set<QString> hiddenSettingsRows;
};

ProfileVisibilityState &ProfileVisState() {
	static ProfileVisibilityState state;
	return state;
}

rpl::event_stream<> &SettingsRowsChangedStream() {
	static rpl::event_stream<> stream;
	return stream;
}

void EnsureProfileVisLoaded() {
	auto &s = ProfileVisState();
	if (s.loaded) return;
	s.loaded = true;
	const auto obj = ReadJsonObject(ProfileVisibilityConfigPath());
	s.directHidden.clear();
	for (const auto &v : obj.value(u"directHidden"_q).toArray()) {
		const auto k = v.toString().trimmed();
		if (!k.isEmpty()) s.directHidden.insert(k);
	}
	s.templates.clear();
	for (const auto &v : obj.value(u"templates"_q).toArray()) {
		const auto to = v.toObject();
		ProfileTemplateEntry e;
		e.id = to.value(u"id"_q).toString().trimmed();
		e.name = to.value(u"name"_q).toString().trimmed();
		e.enabled = to.value(u"enabled"_q).toBool(false);
		for (const auto &hk : to.value(u"hiddenKeys"_q).toArray()) {
			const auto k = hk.toString().trimmed();
			if (!k.isEmpty()) e.hiddenKeys.insert(k);
		}
		if (!e.id.isEmpty() && !e.name.isEmpty()) {
			s.templates.push_back(std::move(e));
		}
	}
	s.hiddenSettingsRows.clear();
	for (const auto &v : obj.value(u"hiddenSettingsRows"_q).toArray()) {
		const auto k = v.toString().trimmed();
		if (!k.isEmpty()) s.hiddenSettingsRows.insert(k);
	}
}

void SaveProfileVisState() {
	EnsureProfileVisLoaded();
	const auto &s = ProfileVisState();
	QJsonArray directArr;
	for (const auto &k : s.directHidden) directArr.append(k);
	QJsonArray tplArr;
	for (const auto &t : s.templates) {
		QJsonObject to;
		to.insert(u"id"_q, t.id);
		to.insert(u"name"_q, t.name);
		to.insert(u"enabled"_q, t.enabled);
		QJsonArray hArr;
		for (const auto &k : t.hiddenKeys) hArr.append(k);
		to.insert(u"hiddenKeys"_q, hArr);
		tplArr.append(to);
	}
	QJsonArray setArr;
	for (const auto &k : s.hiddenSettingsRows) setArr.append(k);

	QJsonObject root;
	root.insert(u"directHidden"_q, directArr);
	root.insert(u"templates"_q, tplArr);
	root.insert(u"hiddenSettingsRows"_q, setArr);
	WriteJsonAtomic(ProfileVisibilityConfigPath(), root);
	SettingsRowsChangedStream().fire({});
	RepaintAllTopLevelWidgets();
}

[[nodiscard]] QString ExportTemplateShareCode(const QString &name, const std::set<QString> &hiddenKeys) {
	QJsonObject obj;
	obj.insert(u"v"_q, 1);
	obj.insert(u"name"_q, name.trimmed().isEmpty() ? u"Мой шаблон"_q : name.trimmed());
	QJsonArray arr;
	for (const auto &k : hiddenKeys) arr.append(k);
	obj.insert(u"hidden"_q, arr);
	const auto b64 = QJsonDocument(obj).toJson(QJsonDocument::Compact).toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
	return u"mt-profile-tpl://"_q + QString::fromLatin1(b64);
}

[[nodiscard]] std::optional<ProfileTemplateEntry> ImportTemplateShareCode(const QString &rawCode) {
	auto s = rawCode.trimmed();
	if (!s.startsWith(u"mt-profile-tpl://"_q, Qt::CaseInsensitive)) {
		return std::nullopt;
	}
	const auto b64 = s.mid(QStringLiteral("mt-profile-tpl://").size()).trimmed().toLatin1();
	const auto jsonBytes = QByteArray::fromBase64(b64, QByteArray::Base64UrlEncoding);
	const auto doc = QJsonDocument::fromJson(jsonBytes);
	if (!doc.isObject()) {
		return std::nullopt;
	}
	const auto obj = doc.object();
	ProfileTemplateEntry out;
	out.id = u"tpl_%1_%2"_q.arg(QDateTime::currentMSecsSinceEpoch()).arg(base::RandomValue<uint32>() % 10000);
	out.name = obj.value(u"name"_q).toString().trimmed().left(48);
	if (out.name.isEmpty()) out.name = u"Импортированный шаблон"_q;
	out.enabled = true;
	const auto arr = obj.value(u"hidden"_q).isArray()
		? obj.value(u"hidden"_q).toArray()
		: obj.value(u"hiddenKeys"_q).toArray();
	for (const auto &v : arr) {
		const auto k = v.toString().trimmed();
		if (!k.isEmpty()) out.hiddenKeys.insert(k);
	}
	return out;
}

} // namespace

bool IsProfileButtonsTempRevealed() {
	return ProfileVisState().tempReveal;
}

void ToggleProfileButtonsTempReveal(Window::SessionController *controller) {
	auto &s = ProfileVisState();
	s.tempReveal = !s.tempReveal;
	RepaintAllTopLevelWidgets();
	if (controller) {
		controller->showToast(s.tempReveal
			? u"Скрытые элементы шапки профиля временно показаны"_q
			: u"Скрытие элементов профиля снова активно"_q);
	}
}

bool IsProfileElementHidden(const QString &key, bool isOwnProfile) {
	EnsureProfileVisLoaded();
	const auto &s = ProfileVisState();
	if (s.tempReveal && (key.startsWith(u"top_"_q) || key.startsWith(u"act_"_q))) {
		return false;
	}
	for (const auto &item : ProfileElementCatalog()) {
		if (key == QLatin1String(item.key)) {
			if (item.ownOnly && !isOwnProfile) return false;
			if (item.otherOnly && isOwnProfile) return false;
			break;
		}
	}
	if (s.directHidden.find(key) != s.directHidden.end()) {
		return true;
	}
	for (const auto &t : s.templates) {
		if (t.enabled && t.hiddenKeys.find(key) != t.hiddenKeys.end()) {
			return true;
		}
	}
	return false;
}

void SetProfileElementHidden(const QString &key, bool hidden) {
	EnsureProfileVisLoaded();
	auto &s = ProfileVisState();
	if (hidden) {
		s.directHidden.insert(key);
	} else {
		s.directHidden.erase(key);
		for (auto &t : s.templates) {
			if (t.enabled) {
				t.hiddenKeys.erase(key);
			}
		}
	}
	SaveProfileVisState();
}

void ResetAllProfileElementsVisible() {
	EnsureProfileVisLoaded();
	auto &s = ProfileVisState();
	s.directHidden.clear();
	s.tempReveal = false;
	for (auto &t : s.templates) {
		t.enabled = false;
	}
	SaveProfileVisState();
}

QString ProfileConstructorSummary() {
	EnsureProfileVisLoaded();
	const auto &s = ProfileVisState();
	std::set<QString> merged = s.directHidden;
	int activeTpls = 0;
	for (const auto &t : s.templates) {
		if (t.enabled) {
			++activeTpls;
			merged.insert(t.hiddenKeys.begin(), t.hiddenKeys.end());
		}
	}
	if (merged.empty()) {
		return u"Стандарт (все кнопки)"_q;
	}
	if (activeTpls > 0) {
		return u"Шаблонов: %1 (скрыто %2)"_q.arg(activeTpls).arg(merged.size());
	}
	return u"Скрыто: %1"_q.arg(merged.size());
}

void ShowProfileTemplatesManagerBox(not_null<Window::SessionController*> controller) {
	EnsureProfileVisLoaded();
	const auto weakCtrl = base::make_weak(controller);

	auto openTemplateBuilder = [=](std::optional<int> editIndex) {
		const auto ctrl = weakCtrl.get();
		if (!ctrl) return;
		EnsureProfileVisLoaded();
		ProfileTemplateEntry initial;
		if (editIndex && *editIndex >= 0 && *editIndex < int(ProfileVisState().templates.size())) {
			initial = ProfileVisState().templates[*editIndex];
		} else {
			initial.id = u"tpl_%1"_q.arg(QDateTime::currentMSecsSinceEpoch());
			initial.name = u"Мой шаблон %1"_q.arg(ProfileVisState().templates.size() + 1);
			initial.hiddenKeys = ProfileVisState().directHidden;
			initial.enabled = true;
		}
		const auto workingSet = std::make_shared<std::set<QString>>(initial.hiddenKeys);

		ctrl->show(Box([=](not_null<Ui::GenericBox*> bbox) {
			bbox->setTitle(rpl::single(editIndex ? u"Редактор шаблона профиля"_q : u"Создать свой шаблон профиля"_q));
			bbox->setWidth(st::boxWideWidth);
			const auto layout = bbox->verticalLayout();
			const auto nameField = bbox->addRow(object_ptr<Ui::InputField>(
				layout,
				st::defaultInputField,
				rpl::single(u"Название шаблона"_q),
				initial.name));

			bbox->addRow(object_ptr<Ui::FlatLabel>(
				layout,
				rpl::single(u"Отметьте галочками элементы, которые должны ОСТАВАТЬСЯ ВИДИМЫМИ. Снятая галочка скрывает кнопку или строку при включении шаблона."_q),
				st::boxDividerLabel));

			QString lastCat;
			for (const auto &item : ProfileElementCatalog()) {
				const QString cat = QString::fromUtf8(item.category);
				const QString key = QString::fromUtf8(item.key);
				const QString title = QString::fromUtf8(item.title);
				if (cat != lastCat) {
					lastCat = cat;
					Ui::AddSkip(layout);
					Ui::AddSubsectionTitle(layout, rpl::single(cat));
				}
				const bool currentlyVisible = (workingSet->find(key) == workingSet->end());
				const auto cb = bbox->addRow(object_ptr<Ui::Checkbox>(
					layout,
					title,
					currentlyVisible,
					st::defaultBoxCheckbox));
				cb->checkedChanges() | rpl::on_next([=](bool visible) {
					if (visible) {
						workingSet->erase(key);
					} else {
						workingSet->insert(key);
					}
				}, cb->lifetime());
			}

			bbox->addButton(tr::lng_settings_save(), [=] {
				EnsureProfileVisLoaded();
				ProfileTemplateEntry saved = initial;
				saved.name = nameField->getLastText().trimmed().left(48);
				if (saved.name.isEmpty()) saved.name = u"Свой шаблон"_q;
				saved.hiddenKeys = *workingSet;
				saved.enabled = true;
				auto &list = ProfileVisState().templates;
				if (editIndex && *editIndex >= 0 && *editIndex < int(list.size())) {
					list[*editIndex] = std::move(saved);
				} else {
					list.push_back(std::move(saved));
				}
				SaveProfileVisState();
				bbox->closeBox();
				if (const auto c = weakCtrl.get()) {
					c->showToast(u"Шаблон сохранён и включён"_q);
					ShowProfileTemplatesManagerBox(c);
				}
			});
			bbox->addLeftButton(tr::lng_cancel(), [=] { bbox->closeBox(); });
		}));
	};

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Свои шаблоны профиля (мультивыбор)"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		auto reopen = [=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowProfileTemplatesManagerBox(c);
			}
		};

		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(u"Можно включать сразу несколько шаблонов одновременно — их скрытые элементы объединяются. Любым шаблоном можно поделиться кодом mt-profile-tpl://."_q),
			st::boxLabel));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"+ Создать новый шаблон в удобном конструкторе..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			openTemplateBuilder(std::nullopt);
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Импортировать шаблон mt-profile-tpl:// из буфера обмена"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const auto clip = QGuiApplication::clipboard()
				? QGuiApplication::clipboard()->text().trimmed()
				: QString();
			const auto parsed = ImportTemplateShareCode(clip);
			if (!parsed) {
				if (const auto c = weakCtrl.get()) {
					c->showToast(u"В буфере обмена нет кода mt-profile-tpl://"_q);
				}
				return;
			}
			EnsureProfileVisLoaded();
			ProfileVisState().templates.push_back(*parsed);
			SaveProfileVisState();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Импортирован и включён шаблон «%1»"_q.arg(parsed->name));
			}
			reopen();
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Скопировать текущие настройки как код mt-profile-tpl://"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			EnsureProfileVisLoaded();
			std::set<QString> merged = ProfileVisState().directHidden;
			for (const auto &t : ProfileVisState().templates) {
				if (t.enabled) merged.insert(t.hiddenKeys.begin(), t.hiddenKeys.end());
			}
			const auto code = ExportTemplateShareCode(u"MediaTok Profile"_q, merged);
			if (auto *cb = QGuiApplication::clipboard()) {
				cb->setText(code);
			}
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Код mt-profile-tpl:// скопирован в буфер обмена"_q);
			}
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(
			container,
			rpl::single(u"Мои шаблоны (%1)"_q.arg(ProfileVisState().templates.size())));

		if (ProfileVisState().templates.empty()) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				container,
				rpl::single(u"У вас пока нет сохранённых шаблонов. Нажмите «Создать новый шаблон» выше или импортируйте код mt-profile-tpl://."_q),
				st::boxDividerLabel));
		} else {
			for (int i = 0; i < int(ProfileVisState().templates.size()); ++i) {
				const auto tpl = ProfileVisState().templates[i];
				const auto cb = box->addRow(object_ptr<Ui::Checkbox>(
					container,
					u"%1 (скрывает %2 элем.)"_q.arg(tpl.name).arg(tpl.hiddenKeys.size()),
					tpl.enabled,
					st::defaultBoxCheckbox));
				cb->checkedChanges() | rpl::on_next([=](bool on) {
					EnsureProfileVisLoaded();
					if (i >= 0 && i < int(ProfileVisState().templates.size())) {
						ProfileVisState().templates[i].enabled = on;
						SaveProfileVisState();
					}
				}, cb->lifetime());

				const auto actionsRow = container->add(object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(u"   Изменить / Поделиться / Удалить «%1»..."_q.arg(tpl.name)),
					st::settingsButtonNoIcon));
				actionsRow->setClickedCallback([=] {
					const auto c = weakCtrl.get();
					if (!c) return;
					c->show(Box([=](not_null<Ui::GenericBox*> abox) {
						abox->setTitle(rpl::single(tpl.name));
						const QPointer<Ui::GenericBox> weakABox = abox.get();
						const auto body = abox->verticalLayout();
						body->add(object_ptr<Ui::SettingsButton>(
							body,
							rpl::single(u"Редактировать элементы шаблона..."_q),
							st::infoProfileButton))->setClickedCallback([=] {
							if (weakABox) weakABox->closeBox();
							if (weakBox) weakBox->closeBox();
							openTemplateBuilder(i);
						});
						body->add(object_ptr<Ui::SettingsButton>(
							body,
							rpl::single(u"Скопировать код mt-profile-tpl:// для отправки"_q),
							st::infoProfileButton))->setClickedCallback([=] {
							if (auto *clip = QGuiApplication::clipboard()) {
								clip->setText(ExportTemplateShareCode(tpl.name, tpl.hiddenKeys));
							}
							if (weakABox) weakABox->closeBox();
							if (const auto ctrlNow = weakCtrl.get()) {
								ctrlNow->showToast(u"Код шаблона «%1» скопирован"_q.arg(tpl.name));
							}
						});
						body->add(object_ptr<Ui::SettingsButton>(
							body,
							rpl::single(u"Удалить этот шаблон"_q),
							st::infoBlockButton))->setClickedCallback([=] {
							EnsureProfileVisLoaded();
							if (i >= 0 && i < int(ProfileVisState().templates.size())) {
								ProfileVisState().templates.erase(ProfileVisState().templates.begin() + i);
								SaveProfileVisState();
							}
							if (weakABox) weakABox->closeBox();
							reopen();
						});
						abox->addButton(tr::lng_cancel(), [=] {
							if (weakABox) weakABox->closeBox();
						});
					}));
				});
			}
		}

		box->addButton(rpl::single(u"Назад в конструктор"_q), [=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowProfileConstructorBox(c);
			}
		});
		box->addLeftButton(rpl::single(u"Закрыть"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

void ShowProfileConstructorBox(not_null<Window::SessionController*> controller) {
	EnsureProfileVisLoaded();
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Конструктор профиля"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		auto reopen = [=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowProfileConstructorBox(c);
			}
		};

		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(u"Управляйте видимостью любой кнопки, надписи и раздела в своём и чужих профилях. Подсказка: правый клик или долгое зажатие по пустому месту шапки профиля временно возвращает скрытые верхние кнопки."_q),
			st::boxLabel));

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Быстрые пресеты и свои шаблоны"_q));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Стандарт — показать абсолютно все кнопки и строки"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			ResetAllProfileElementsVisible();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Все кнопки и разделы профиля включены"_q);
			}
			reopen();
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Пресет «Минимализм» (без летящих NFT, рейтинга, архива и лишних кнопок)"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			EnsureProfileVisLoaded();
			ResetAllProfileElementsVisible();
			for (const char *k : {
				"top_floating_gifts", "top_rating", "top_balance_pill",
				"act_gift", "act_post_story", "sec_story_archive",
				"sec_similar_channels", "bot_share_contact", "bot_report"
			}) {
				ProfileVisState().directHidden.insert(QString::fromLatin1(k));
			}
			SaveProfileVisState();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Применён пресет «Минимализм»"_q);
			}
			reopen();
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Пресет «Аноним / Скриншот» (скрыть номер, @юз, ID/DC, дату рега и баланс)"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			EnsureProfileVisLoaded();
			ResetAllProfileElementsVisible();
			for (const char *k : {
				"row_phone", "row_username", "row_id_dc", "row_reg_date",
				"top_qr", "top_balance_pill", "row_business_location"
			}) {
				ProfileVisState().directHidden.insert(QString::fromLatin1(k));
			}
			SaveProfileVisState();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Применён пресет «Аноним / Скриншот»"_q);
			}
			reopen();
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Свои шаблоны: создание, мультивыбор и обмен mt-profile-tpl://..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowProfileTemplatesManagerBox(c);
			}
		});

		QString lastCategory;
		for (const auto &item : ProfileElementCatalog()) {
			const QString cat = QString::fromUtf8(item.category);
			const QString key = QString::fromUtf8(item.key);
			const QString title = QString::fromUtf8(item.title);
			if (cat != lastCategory) {
				lastCategory = cat;
				Ui::AddSkip(container);
				Ui::AddDivider(container);
				Ui::AddSkip(container);
				Ui::AddSubsectionTitle(container, rpl::single(cat));
			}
			const bool isHiddenNow = IsProfileElementHidden(key, !item.otherOnly);
			const auto toggleBtn = container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(title),
				st::settingsButtonNoIcon));
			toggleBtn->toggleOn(rpl::single(!isHiddenNow));
			toggleBtn->toggledChanges() | rpl::on_next([=](bool visible) {
				SetProfileElementHidden(key, !visible);
			}, toggleBtn->lifetime());
		}

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

bool IsSettingsMainRowHidden(const QString &rowKey) {
	EnsureProfileVisLoaded();
	const auto &s = ProfileVisState().hiddenSettingsRows;
	return s.find(rowKey) != s.end();
}

void SetSettingsMainRowHidden(const QString &rowKey, bool hidden) {
	EnsureProfileVisLoaded();
	auto &s = ProfileVisState().hiddenSettingsRows;
	if (hidden) {
		s.insert(rowKey);
	} else {
		s.erase(rowKey);
	}
	SaveProfileVisState();
}

void ResetAllSettingsMainRowsVisible() {
	EnsureProfileVisLoaded();
	ProfileVisState().hiddenSettingsRows.clear();
	SaveProfileVisState();
}

rpl::producer<bool> SettingsMainRowShownValue(const QString &rowKey) {
	return SettingsRowsChangedStream().events_starting_with({}) | rpl::map([=] {
		return !IsSettingsMainRowHidden(rowKey);
	});
}

QString SettingsTabTogglesSummary() {
	EnsureProfileVisLoaded();
	const int n = int(ProfileVisState().hiddenSettingsRows.size());
	return n == 0 ? u"Все показаны"_q : u"Скрыто: %1"_q.arg(n);
}

void ShowSettingsTabTogglesBox(not_null<Window::SessionController*> controller) {
	EnsureProfileVisLoaded();
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Пункты вкладки Настройки"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(u"Включайте и скрывайте любые строки главного экрана Настроек прямыми тумблерами. Кнопка настроек MediaTok остаётся доступной всегда."_q),
			st::boxLabel));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Показать все пункты (Стандарт)"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			ResetAllSettingsMainRowsVisible();
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Все пункты главного экрана Настроек включены"_q);
				ShowSettingsTabTogglesBox(c);
			}
		});

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Видимость пунктов"_q));

		for (const auto &row : SettingsRowsCatalog()) {
			const QString key = QString::fromUtf8(row.key);
			const QString title = QString::fromUtf8(row.title);
			const auto btn = container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(title),
				st::settingsButtonNoIcon));
			btn->toggleOn(rpl::single(!IsSettingsMainRowHidden(key)));
			btn->toggledChanges() | rpl::on_next([=](bool shown) {
				SetSettingsMainRowHidden(key, !shown);
			}, btn->lifetime());
		}

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

// ============================================================================
// Mass Delete Own Messages Overhaul (All-Time DM/Group Walk, Exact Seconds
// Duration Parser, Direction Picker, Floating Stop Pill, and Deletion Log)
// ============================================================================

namespace {

[[nodiscard]] QString MassDeleteLogPath() {
	return cWorkingDir() + u"tdata/mediatok_mass_delete_log.json"_q;
}

void AppendMassDeleteLogEntry(
		const QString &chatTitle,
		int64 dialogId,
		const QString &scopeTitle,
		int deletedCount,
		bool stoppedByUser,
		const QStringList &sampleSnippets) {
	auto root = ReadJsonObject(MassDeleteLogPath());
	auto arr = root.value(u"entries"_q).toArray();
	QJsonObject entry;
	entry.insert(u"ts"_q, QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH:mm:ss"_q));
	entry.insert(u"chat"_q, chatTitle);
	entry.insert(u"dialogId"_q, QString::number(dialogId));
	entry.insert(u"scope"_q, scopeTitle);
	entry.insert(u"deleted"_q, deletedCount);
	entry.insert(u"stopped"_q, stoppedByUser);
	QJsonArray snips;
	for (const auto &s : sampleSnippets) {
		snips.append(s);
	}
	entry.insert(u"samples"_q, snips);

	QJsonArray nextArr;
	nextArr.append(entry);
	for (int i = 0; i < arr.size() && i < 199; ++i) {
		nextArr.append(arr[i]);
	}
	root.insert(u"entries"_q, nextArr);
	WriteJsonAtomic(MassDeleteLogPath(), root);
}

[[nodiscard]] std::optional<int64> ParseCompoundExactSeconds(const QString &raw) {
	const auto clean = raw.trimmed().toLower();
	if (clean.isEmpty()) {
		return std::nullopt;
	}
	static const QRegularExpression kTokenRe(
		uR"((\d+)\s*(мес(?:яц(?:ев|а)?)?|mo(?:nths?)?|нед(?:ел[ьия])?|w(?:eeks?)?|д(?:н(?:ей|я)|ень)?|d(?:ays?)?|ч(?:ас(?:ов|а)?)?|h(?:ours?|r)?|м(?:ин(?:ут[аы]?)?)?|m(?:in(?:utes?)?)?|с(?:ек(?:унд[аы]?)?)?|s(?:ec(?:onds?)?)?)?)"_q,
		QRegularExpression::CaseInsensitiveOption);

	int64 totalSec = 0;
	int matchedChars = 0;
	auto it = kTokenRe.globalMatch(clean);
	while (it.hasNext()) {
		const auto m = it.next();
		bool ok = false;
		const int64 val = m.captured(1).toLongLong(&ok);
		if (!ok || val < 0) continue;
		const auto unit = m.captured(2).trimmed();
		int64 mult = 1;
		if (unit.startsWith(u"мес"_q) || unit.startsWith(u"mo"_q)) {
			mult = 30LL * 86400LL;
		} else if (unit.startsWith(u"нед"_q) || unit.startsWith(u"w"_q)) {
			mult = 7LL * 86400LL;
		} else if (unit.startsWith(u"д"_q) || unit.startsWith(u"d"_q)) {
			mult = 86400LL;
		} else if (unit.startsWith(u"ч"_q) || unit.startsWith(u"h"_q)) {
			mult = 3600LL;
		} else if (unit.startsWith(u"м"_q) || unit.startsWith(u"m"_q)) {
			mult = 60LL;
		} else {
			mult = 1LL;
		}
		if (val > (100LL * 365LL * 86400LL) / mult) {
			totalSec = 100LL * 365LL * 86400LL;
		} else {
			totalSec += val * mult;
		}
		matchedChars += m.capturedLength();
	}
	if (matchedChars == 0 || totalSec <= 0) {
		return std::nullopt;
	}
	return totalSec;
}

[[nodiscard]] QString FormatExactSecondsHuman(int64 sec) {
	if (sec <= 0) return u"0 сек"_q;
	QStringList parts;
	const int64 months = sec / (30LL * 86400LL);
	sec %= (30LL * 86400LL);
	const int64 days = sec / 86400LL;
	sec %= 86400LL;
	const int64 hours = sec / 3600LL;
	sec %= 3600LL;
	const int64 mins = sec / 60LL;
	const int64 secs = sec % 60LL;
	if (months > 0) parts << u"%1 мес."_q.arg(months);
	if (days > 0) parts << u"%1 дн."_q.arg(days);
	if (hours > 0) parts << u"%1 ч."_q.arg(hours);
	if (mins > 0) parts << u"%1 мин."_q.arg(mins);
	if (secs > 0 || parts.isEmpty()) parts << u"%1 сек."_q.arg(secs);
	return parts.join(' ');
}

struct ActiveMassDeleteJob {
	bool cancelled = false;
	int scanned = 0;
	int collected = 0;
	int deleted = 0;
	QString phaseText;
	QPointer<Ui::RpWidget> pillWidget;
	Fn<void()> refreshPill;
	Fn<void()> closePill;
};

void AttachMassDeleteFloatingPill(
		not_null<Window::SessionController*> controller,
		std::shared_ptr<ActiveMassDeleteJob> job,
		const QString &chatTitle) {
	QWidget *host = controller->window().widget().get();
	if (!host) return;

	auto *pill = new Ui::RpWidget(host);
	job->pillWidget = pill;
	const int pillW = style::ConvertScale(410);
	const int pillH = style::ConvertScale(48);

	auto reposition = [=] {
		if (!job->pillWidget || !job->pillWidget->parentWidget()) return;
		const int pw = job->pillWidget->parentWidget()->width();
		const int w = std::min(pillW, std::max(260, pw - 24));
		job->pillWidget->setGeometry((pw - w) / 2, style::ConvertScale(56), w, pillH);
		job->pillWidget->raise();
	};

	auto *stopBtn = Ui::CreateChild<Ui::RoundButton>(
		pill,
		rpl::single(u"Остановить"_q),
		st::defaultLightButton);
	stopBtn->setFullRadius(true);
	stopBtn->show();
	stopBtn->setClickedCallback([=] {
		job->cancelled = true;
		job->phaseText = u"Остановлено пользователем"_q;
		if (job->refreshPill) job->refreshPill();
	});

	pill->sizeValue() | rpl::on_next([=](QSize sz) {
		stopBtn->moveToRight(
			style::ConvertScale(10),
			(sz.height() - stopBtn->height()) / 2,
			sz.width());
	}, pill->lifetime());

	pill->paintRequest() | rpl::on_next([=] {
		if (!job->pillWidget) return;
		QPainter p(job->pillWidget.data());
		p.setRenderHint(QPainter::Antialiasing, true);
		const QRect r = job->pillWidget->rect();
		QPainterPath bgPath;
		bgPath.addRoundedRect(r.adjusted(1, 1, -1, -1), 14, 14);
		p.fillPath(bgPath, st::boxBg->c);
		p.setPen(QPen(st::windowSubTextFg->c, 1.0));
		p.drawPath(bgPath);

		const int textMaxW = std::max(60, r.width() - stopBtn->width() - style::ConvertScale(32));
		p.setFont(st::semiboldFont);
		p.setPen(st::windowFg->c);
		const QString topLine = u"Удаление моих сообщений: %1"_q.arg(chatTitle);
		p.drawText(
			QRect(style::ConvertScale(14), style::ConvertScale(6), textMaxW, style::ConvertScale(18)),
			Qt::AlignLeft | Qt::AlignVCenter,
			p.fontMetrics().elidedText(topLine, Qt::ElideRight, textMaxW));

		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg->c);
		const QString subLine = job->phaseText.isEmpty()
			? u"Найдено: %1 | Удалено: %2"_q.arg(job->collected).arg(job->deleted)
			: job->phaseText;
		p.drawText(
			QRect(style::ConvertScale(14), style::ConvertScale(24), textMaxW, style::ConvertScale(18)),
			Qt::AlignLeft | Qt::AlignVCenter,
			p.fontMetrics().elidedText(subLine, Qt::ElideRight, textMaxW));
	}, pill->lifetime());

	base::install_event_filter(pill, host, [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Resize || e->type() == QEvent::Move) {
			reposition();
		}
		return base::EventFilterResult::Continue;
	});
	QObject::connect(host, &QObject::destroyed, pill, [=] {
		job->pillWidget = nullptr;
	});

	job->refreshPill = [=] {
		if (job->pillWidget) {
			reposition();
			job->pillWidget->update();
		}
	};
	job->closePill = [=] {
		if (job->pillWidget) {
			job->pillWidget->hide();
			job->pillWidget->deleteLater();
			job->pillWidget = nullptr;
		}
	};

	pill->show();
	reposition();
}

void StartMassDeleteJob(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		TimeId sinceDate,
		bool mediaOnly,
		bool oldestFirst,
		MsgId topicRootId,
		const QString &scopeLabel) {
	static std::weak_ptr<ActiveMassDeleteJob> gRunningMassDelete;
	if (const auto active = gRunningMassDelete.lock(); active && !active->cancelled) {
		controller->showToast(u"Пакетное удаление уже выполняется — нажмите «Остановить» на плашке сверху"_q);
		return;
	}
	const auto session = &peer->session();
	const auto weakSession = base::make_weak(session);
	const auto weakCtrl = base::make_weak(controller);
	const auto peerId = peer->id;
	const int64 dialogId = VisualDialogId(peer);
	const QString chatTitle = peer->name();

	auto job = std::make_shared<ActiveMassDeleteJob>();
	gRunningMassDelete = job;
	job->phaseText = u"Сканирование истории чата..."_q;
	AttachMassDeleteFloatingPill(controller, job, chatTitle);

	auto collected = std::make_shared<std::vector<MsgId>>();
	auto seenIds = std::make_shared<std::unordered_set<int64>>();
	auto snippets = std::make_shared<QStringList>();
	auto usedSearchFallback = std::make_shared<bool>(false);

	const auto removeNext = std::make_shared<Fn<void(int)>>();
	const auto requestNext = std::make_shared<Fn<void(MsgId, bool)>>();
	const auto finishJob = std::make_shared<Fn<void()>>();

	*finishJob = [=] {
		AppendMassDeleteLogEntry(
			chatTitle,
			dialogId,
			scopeLabel,
			job->deleted,
			job->cancelled,
			*snippets);
		if (job->closePill) {
			job->closePill();
		}
		if (const auto ctrl = weakCtrl.get()) {
			if (job->cancelled) {
				ctrl->showToast(u"Остановлено: удалено %1 ваших сообщений (записано в журнал)"_q.arg(job->deleted));
			} else if (job->deleted == 0) {
				ctrl->showToast(u"Ваши сообщения по выбранному фильтру не найдены"_q);
			} else {
				ctrl->showToast(u"Готово: удалено %1 ваших сообщений в «%2»"_q.arg(job->deleted).arg(chatTitle));
			}
		}
		if (const auto s = weakSession.get()) {
			crl::on_main(s, [removeNext, requestNext, finishJob] {
				*removeNext = nullptr;
				*requestNext = nullptr;
				*finishJob = nullptr;
			});
		}
	};

	*removeNext = [=](int index) {
		const auto s = weakSession.get();
		if (!s || job->cancelled || index >= int(collected->size())) {
			(*finishJob)();
			return;
		}
		const auto livePeer = s->data().peerLoaded(peerId);
		if (!livePeer) {
			(*finishJob)();
			return;
		}

		QVector<MTPint> ids;
		ids.reserve(std::min<int>(100, int(collected->size()) - index));
		for (int i = 0; i < 100 && (index + i) < int(collected->size()); ++i) {
			ids.push_back(MTP_int((*collected)[index + i].bare));
		}

		job->phaseText = u"Удалено %1 из %2..."_q.arg(job->deleted).arg(collected->size());
		if (job->refreshPill) job->refreshPill();

		const auto done = [=](const MTPmessages_AffectedMessages &result) {
			const auto sess = weakSession.get();
			if (!sess) return;
			if (const auto p = sess->data().peerLoaded(peerId)) {
				sess->api().applyAffectedMessages(p, result);
				if (p->isChannel()) {
					sess->data().processMessagesDeleted(peerId, ids);
				} else {
					sess->data().processNonChannelMessagesDeleted(ids);
				}
			}
			job->deleted = index + ids.size();
			job->phaseText = u"Удалено %1 из %2..."_q.arg(job->deleted).arg(collected->size());
			if (job->refreshPill) job->refreshPill();
			if (job->cancelled || job->deleted >= int(collected->size())) {
				(*finishJob)();
				return;
			}
			const auto delay = crl::time(380 + int(base::RandomValue<uint32>() % 260));
			base::call_delayed(delay, sess, [=] {
				(*removeNext)(job->deleted);
			});
		};

		const auto fail = [=](const MTP::Error &error) {
			const auto sess = weakSession.get();
			if (!sess || job->cancelled) {
				(*finishJob)();
				return;
			}
			const auto type = error.type();
			if (type.startsWith(u"FLOOD_WAIT_"_q) || type.startsWith(u"FLOOD_PREMIUM_WAIT_"_q)) {
				const int underscore = type.lastIndexOf('_');
				const int waitSec = std::clamp(underscore >= 0 ? type.mid(underscore + 1).toInt() : 2, 1, 3600);
				job->phaseText = u"Пауза Telegram FloodWait %1 сек (удалено %2/%3)..."_q
					.arg(waitSec).arg(job->deleted).arg(collected->size());
				if (job->refreshPill) job->refreshPill();
				base::call_delayed(crl::time(waitSec) * 1000, sess, [=] {
					(*removeNext)(index);
				});
				return;
			}
			if (type == u"MESSAGE_DELETE_FORBIDDEN"_q
				|| type == u"MSG_ID_INVALID"_q
				|| type == u"MESSAGE_ID_INVALID"_q) {
				base::call_delayed(crl::time(300), sess, [=] {
					(*removeNext)(index + ids.size());
				});
				return;
			}
			(*finishJob)();
		};

		if (const auto channel = livePeer->asChannel()) {
			s->api().request(MTPchannels_DeleteMessages(
				channel->inputChannel(),
				MTP_vector<MTPint>(ids)
			)).done(done).fail(fail).handleFloodErrors().send();
		} else {
			using Flag = MTPmessages_DeleteMessages::Flag;
			s->api().request(MTPmessages_DeleteMessages(
				MTP_flags(Flag::f_revoke),
				MTP_vector<MTPint>(ids)
			)).done(done).fail(fail).handleFloodErrors().send();
		}
	};

	auto beginDeletionPhase = [=] {
		if (job->cancelled || collected->empty()) {
			(*finishJob)();
			return;
		}
		if (oldestFirst) {
			std::sort(collected->begin(), collected->end());
		} else {
			std::sort(collected->begin(), collected->end(), std::greater<MsgId>());
		}
		(*removeNext)(0);
	};

	*requestNext = [=](MsgId from, bool useGetHistory) {
		const auto s = weakSession.get();
		if (!s || job->cancelled) {
			(*finishJob)();
			return;
		}
		const auto livePeer = s->data().peerLoaded(peerId);
		if (!livePeer) {
			(*finishJob)();
			return;
		}
		const int mtpOffsetId = int(std::clamp(from.bare, int64(0), int64(0x3FFFFFFF)));

		const auto onPage = [=](const Api::HistoryRequestResult &result) {
			const auto sess = weakSession.get();
			if (!sess || job->cancelled) {
				(*finishJob)();
				return;
			}
			const auto curPeer = sess->data().peerLoaded(peerId);
			if (!curPeer) {
				(*finishJob)();
				return;
			}
			auto parsed = Api::ParseHistoryResult(
				curPeer,
				from,
				Data::LoadDirection::Before,
				result);
			const int rawCount = [&] {
				switch (result.type()) {
				case mtpc_messages_messages:
					return int(result.c_messages_messages().vmessages().v.size());
				case mtpc_messages_messagesSlice:
					return int(result.c_messages_messagesSlice().vmessages().v.size());
				case mtpc_messages_channelMessages:
					return int(result.c_messages_channelMessages().vmessages().v.size());
				default:
					return 0;
				}
			}();

			MsgId minId;
			bool reachedOlderThanCutoff = false;
			for (const auto &id : parsed.messageIds) {
				if (!minId || id < minId) {
					minId = id;
				}
				++job->scanned;
				if (const auto item = curPeer->owner().message(curPeer->id, id)) {
					if (sinceDate > 0 && item->date() < sinceDate) {
						reachedOlderThanCutoff = true;
						continue;
					}
					const bool isMine = item->out()
						|| (item->from() && item->from()->isSelf());
					if (!isMine || item->isService()) {
						continue;
					}
					if (topicRootId != 0 && item->topicRootId() != topicRootId && item->id != topicRootId) {
						continue;
					}
					if (mediaOnly) {
						const auto m = item->media();
						const bool hasPhotoOrVideo = m && (
							m->photo()
							|| (m->document() && (m->document()->isVideoFile() || m->document()->isVideoMessage() || m->document()->isAnimation())));
						if (!hasPhotoOrVideo) {
							continue;
						}
					}
					if (seenIds->insert(id.bare).second) {
						collected->push_back(id);
						job->collected = int(collected->size());
						if (snippets->size() < 12) {
							auto txt = item->originalText().text.simplified().left(70);
							if (txt.isEmpty() && item->media()) {
								txt = u"[Медиа]"_q;
							}
							if (!txt.isEmpty()) {
								snippets->push_back(u"#%1: %2"_q.arg(id.bare).arg(txt));
							}
						}
					}
				}
			}

			job->phaseText = u"Сканирование: проверено %1, найдено моих %2..."_q
				.arg(job->scanned)
				.arg(job->collected);
			if (job->refreshPill) job->refreshPill();

			if (!reachedOlderThanCutoff && rawCount > 0 && minId > MsgId(1) && (!from || minId < from)) {
				base::call_delayed(crl::time(220), sess, [=] {
					(*requestNext)(minId, useGetHistory);
				});
			} else if (!useGetHistory && collected->empty() && !*usedSearchFallback) {
				// Fallback to full getHistory walk if messages.search index was empty
				*usedSearchFallback = true;
				base::call_delayed(crl::time(220), sess, [=] {
					(*requestNext)(MsgId(0), true);
				});
			} else {
				beginDeletionPhase();
			}
		};

		const auto onFail = [=](const MTP::Error &) {
			if (!useGetHistory && !*usedSearchFallback) {
				*usedSearchFallback = true;
				(*requestNext)(MsgId(0), true);
				return;
			}
			beginDeletionPhase();
		};

		if (useGetHistory) {
			s->api().request(MTPmessages_GetHistory(
				livePeer->input(),
				MTP_int(mtpOffsetId),
				MTP_int(0),
				MTP_int(0),
				MTP_int(100),
				MTP_int(0),
				MTP_int(0),
				MTP_long(0)
			)).done(onPage).fail(onFail).handleFloodErrors().send();
		} else {
			using Flag = MTPmessages_Search::Flag;
			auto flags = Flag::f_from_id | (topicRootId != 0 ? Flag::f_top_msg_id : Flag(0));
			const auto filter = mediaOnly
				? MTP_inputMessagesFilterPhotoVideo()
				: MTP_inputMessagesFilterEmpty();
			s->api().request(MTPmessages_Search(
				MTP_flags(flags),
				livePeer->input(),
				MTP_string(),
				MTP_inputPeerSelf(),
				MTPInputPeer(),
				MTPVector<MTPReaction>(),
				MTP_int(topicRootId.bare),
				filter,
				MTP_int(0),
				MTP_int(0),
				MTP_int(mtpOffsetId),
				MTP_int(0),
				MTP_int(100),
				MTP_int(0),
				MTP_int(0),
				MTP_long(0)
			)).done(onPage).fail(onFail).handleFloodErrors().send();
		}
	};

	// For 1-on-1 DMs and basic chats, messages.getHistory walks 100% of history reliably without search-index gaps
	const bool walkViaGetHistory = peer->isUser() || peer->isChat();
	(*requestNext)(MsgId(0), walkViaGetHistory);
}

} // namespace

void ShowMassDeleteLogBox(not_null<Window::SessionController*> controller) {
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Журнал удалённых мной сообщений"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		const auto root = ReadJsonObject(MassDeleteLogPath());
		const auto arr = root.value(u"entries"_q).toArray();

		if (arr.isEmpty()) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				container,
				rpl::single(u"Журнал пока пуст. Здесь сохраняется история всех пакетных удалений ваших сообщений с датой, чатом, режимом и примерами."_q),
				st::boxLabel));
		} else {
			box->addRow(object_ptr<Ui::FlatLabel>(
				container,
				rpl::single(u"Записей в журнале: %1"_q.arg(arr.size())),
				st::boxDividerLabel));

			container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Очистить журнал удалений"_q),
				st::infoBlockButton))->setClickedCallback([=] {
				QFile::remove(MassDeleteLogPath());
				if (weakBox) weakBox->closeBox();
				if (const auto c = weakCtrl.get()) {
					c->showToast(u"Журнал удалённых сообщений очищен"_q);
				}
			});

			for (int i = 0; i < arr.size() && i < 60; ++i) {
				const auto e = arr[i].toObject();
				const auto ts = e.value(u"ts"_q).toString();
				const auto chat = e.value(u"chat"_q).toString();
				const auto scope = e.value(u"scope"_q).toString();
				const int count = e.value(u"deleted"_q).toInt(0);
				const bool stopped = e.value(u"stopped"_q).toBool(false);
				QStringList samples;
				for (const auto &sv : e.value(u"samples"_q).toArray()) {
					samples << sv.toString();
				}
				Ui::AddSkip(container);
				Ui::AddDivider(container);
				Ui::AddSkip(container);
				QString text = u"[%1] %2 — удалено: %3 (%4)%5"_q
					.arg(ts, chat)
					.arg(count)
					.arg(scope)
					.arg(stopped ? u" [Остановлено]"_q : QString());
				if (!samples.isEmpty()) {
					text += u"\nПримеры: "_q + samples.mid(0, 4).join(u" | "_q);
				}
				box->addRow(object_ptr<Ui::FlatLabel>(
					container,
					rpl::single(text),
					st::boxLabel));
			}
		}

		box->addButton(rpl::single(u"Закрыть"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

void ShowMassDeleteOwnMessagesBox(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		MsgId topicRootId) {
	if (controller->showFrozenError()) {
		return;
	}
	const auto weakCtrl = base::make_weak(controller);
	const auto weakSession = base::make_weak(&peer->session());
	const auto peerId = peer->id;
	const QString chatName = peer->name();

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Удалить мои сообщения в чате"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(u"Чат: «%1»\nУдаляются ТОЛЬКО ваши сообщения у всех участников (не весь аккаунт Telegram). Во время удаления сверху висит плашка с мгновенной кнопкой «Остановить»."_q.arg(chatName)),
			st::boxLabel));

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Диапазон удаления"_q));

		const auto scopeGroup = std::make_shared<Ui::RadiobuttonGroup>(0);
		const std::pair<int, QString> scopes[] = {
			{ 0, u"Все мои сообщения за всё время (без ограничения 7 дней)"_q },
			{ 1, u"За точный период (посекундно: мес. / дни / часы / мин. / сек.)"_q },
			{ 2, u"За последние 24 часа"_q },
			{ 3, u"За последние 7 дней"_q },
			{ 4, u"Только мои медиа (фото и видео за всё время)"_q },
		};
		for (const auto &[val, label] : scopes) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				scopeGroup,
				val,
				label,
				st::autolockButton));
		}

		const auto exactPeriodField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Точный период (пример: 5 месяцев 4 дня 100 секунд)"_q),
			u"4 дня 5 месяцев 100 секунд"_q));
		const QPointer<Ui::InputField> weakExactField = exactPeriodField;

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Порядок обхода сообщений"_q));
		const auto dirGroup = std::make_shared<Ui::RadiobuttonGroup>(0);
		box->addRow(object_ptr<Ui::Radiobutton>(
			container,
			dirGroup,
			0,
			u"Сначала новые (снизу вверх)"_q,
			st::autolockButton));
		box->addRow(object_ptr<Ui::Radiobutton>(
			container,
			dirGroup,
			1,
			u"Сначала старые (сверху вниз)"_q,
			st::autolockButton));

		std::shared_ptr<Ui::RadiobuttonGroup> topicGroup;
		if (topicRootId != 0 && peer->isForum()) {
			Ui::AddSkip(container);
			Ui::AddSubsectionTitle(container, rpl::single(u"Область в форуме"_q));
			topicGroup = std::make_shared<Ui::RadiobuttonGroup>(0);
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				topicGroup,
				0,
				u"Только текущий топик"_q,
				st::autolockButton));
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				topicGroup,
				1,
				u"Вся группа целиком"_q,
				st::autolockButton));
		}

		Ui::AddSkip(container);
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Открыть журнал удалённых мной сообщений..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (const auto c = weakCtrl.get()) {
				ShowMassDeleteLogBox(c);
			}
		});

		box->addButton(
			rpl::single(u"Начать удаление"_q),
			[=] {
				const auto c = weakCtrl.get();
				const auto s = weakSession.get();
				if (!c || !s) return;
				const auto livePeer = s->data().peerLoaded(peerId);
				if (!livePeer) return;

				const int sc = scopeGroup->current();
				TimeId sinceDate = 0;
				bool mediaOnly = false;
				QString scopeLabel = u"Все мои сообщения"_q;

				if (sc == 1) {
					const auto rawStr = weakExactField ? weakExactField->getLastText() : QString();
					const auto parsedSec = ParseCompoundExactSeconds(rawStr);
					if (!parsedSec || *parsedSec <= 0) {
						c->showToast(u"Укажите период, например: 5 месяцев 4 дня 100 секунд"_q);
						return;
					}
					const int64 nowTs = base::unixtime::now();
					sinceDate = TimeId(std::max<int64>(1, nowTs - *parsedSec));
					scopeLabel = u"За %1"_q.arg(FormatExactSecondsHuman(*parsedSec));
				} else if (sc == 2) {
					sinceDate = base::unixtime::now() - 86400;
					scopeLabel = u"За 24 часа"_q;
				} else if (sc == 3) {
					sinceDate = base::unixtime::now() - 7 * 86400;
					scopeLabel = u"За 7 дней"_q;
				} else if (sc == 4) {
					mediaOnly = true;
					scopeLabel = u"Только мои фото и видео"_q;
				}

				const bool oldestFirst = (dirGroup->current() == 1);
				const MsgId effectiveTopic = (topicGroup && topicGroup->current() == 0)
					? topicRootId
					: MsgId(0);

				if (weakBox) weakBox->closeBox();
				StartMassDeleteJob(
					c,
					livePeer,
					sinceDate,
					mediaOnly,
					oldestFirst,
					effectiveTopic,
					scopeLabel);
			},
			st::attentionBoxButton);

		box->addLeftButton(tr::lng_cancel(), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

// ============================================================================
// 5-Second Floating Undo Bar for Single / Selected Message Deletions
// ============================================================================

bool UndoDeleteBarEnabled() {
	EnsureDesignStateLoaded();
	return DesignState().undoDeleteEnabled;
}

void SetUndoDeleteBarEnabled(bool enabled) {
	EnsureDesignStateLoaded();
	DesignState().undoDeleteEnabled = enabled;
	SaveDesignState();
}

bool ScheduleDeleteWithUndoBar(
		not_null<Main::Session*> session,
		const MessageIdsList &ids,
		bool revoke) {
	if (!UndoDeleteBarEnabled() || ids.empty()) {
		return false;
	}
	Window::SessionController *controller = session->tryResolveWindow();
	if (!controller) {
		return false;
	}
	QWidget *host = controller->window().widget().get();
	if (!host) {
		return false;
	}

	struct UndoBatchItem {
		FullMsgId id;
		bool revoke = false;
	};
	struct ActiveUndoSession {
		bool finished = false;
		int remainingSec = 5;
		std::vector<UndoBatchItem> items;
		QPointer<Ui::RpWidget> bar;
		QPointer<QTimer> timer;
		Fn<void()> commitNow;
	};
	static std::unordered_map<Main::Session*, std::shared_ptr<ActiveUndoSession>> gActiveUndoBySession;

	if (const auto it = gActiveUndoBySession.find(session.get());
		it != gActiveUndoBySession.end() && it->second && !it->second->finished && it->second->bar) {
		auto &active = it->second;
		for (const auto &fullId : ids) {
			const auto exists = std::any_of(
				active->items.begin(),
				active->items.end(),
				[&](const UndoBatchItem &x) { return x.id == fullId; });
			if (!exists) {
				active->items.push_back({ fullId, revoke });
			}
		}
		active->remainingSec = 5;
		if (active->timer) {
			active->timer->start();
		}
		active->bar->raise();
		active->bar->update();
		return true;
	}

	auto state = std::make_shared<ActiveUndoSession>();
	for (const auto &fullId : ids) {
		state->items.push_back({ fullId, revoke });
	}
	gActiveUndoBySession[session.get()] = state;

	const auto rawSessionPtr = session.get();
	const auto weakSession = base::make_weak(session);
	const auto weakCtrl = base::make_weak(controller);

	auto *bar = new Ui::RpWidget(host);
	state->bar = bar;
	const int barW = style::ConvertScale(400);
	const int barH = style::ConvertScale(46);

	auto reposition = [=] {
		if (!state->bar || !state->bar->parentWidget()) return;
		const int pw = state->bar->parentWidget()->width();
		const int ph = state->bar->parentWidget()->height();
		const int w = std::min(barW, std::max(260, pw - 24));
		state->bar->setGeometry((pw - w) / 2, std::max(24, ph - barH - style::ConvertScale(68)), w, barH);
		state->bar->raise();
	};

	auto closeBar = [=] {
		if (const auto it = gActiveUndoBySession.find(rawSessionPtr);
			it != gActiveUndoBySession.end() && it->second == state) {
			gActiveUndoBySession.erase(it);
		}
		if (state->timer) {
			state->timer->stop();
			state->timer->deleteLater();
			state->timer = nullptr;
		}
		if (state->bar) {
			state->bar->hide();
			state->bar->deleteLater();
			state->bar = nullptr;
		}
	};

	auto commitDeleteNow = [=] {
		if (state->finished) {
			return;
		}
		state->finished = true;
		closeBar();
		if (const auto s = weakSession.get()) {
			MessageIdsList revokeIds;
			MessageIdsList localIds;
			for (const auto &entry : state->items) {
				if (entry.revoke) {
					revokeIds.push_back(entry.id);
				} else {
					localIds.push_back(entry.id);
				}
			}
			if (!revokeIds.empty()) {
				s->data().histories().deleteMessages(revokeIds, true);
			}
			if (!localIds.empty()) {
				s->data().histories().deleteMessages(localIds, false);
			}
			s->data().sendHistoryChangeNotifications();
		}
	};
	state->commitNow = commitDeleteNow;

	session->lifetime().add([state] {
		if (state && !state->finished && state->commitNow) {
			state->commitNow();
		}
	});
	QObject::connect(host, &QObject::destroyed, bar, [state] {
		if (state && !state->finished && state->commitNow) {
			state->commitNow();
		}
	});
	base::install_event_filter(bar, host, [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Resize || e->type() == QEvent::Move) {
			reposition();
		}
		return base::EventFilterResult::Continue;
	});

	auto *undoBtn = Ui::CreateChild<Ui::RoundButton>(
		bar,
		rpl::single(u"Отменить"_q),
		st::defaultLightButton);
	undoBtn->setFullRadius(true);
	undoBtn->show();
	undoBtn->setClickedCallback([=] {
		if (state->finished) return;
		state->finished = true;
		closeBar();
		if (const auto c = weakCtrl.get()) {
			c->showToast(u"Удаление отменено"_q);
		}
	});

	bar->sizeValue() | rpl::on_next([=](QSize sz) {
		undoBtn->moveToRight(
			style::ConvertScale(10),
			(sz.height() - undoBtn->height()) / 2,
			sz.width());
	}, bar->lifetime());

	bar->paintRequest() | rpl::on_next([=] {
		if (!state->bar) return;
		QPainter p(state->bar.data());
		p.setRenderHint(QPainter::Antialiasing, true);
		const QRect r = state->bar->rect();
		QPainterPath path;
		path.addRoundedRect(r.adjusted(1, 1, -1, -1), 14, 14);
		p.fillPath(path, st::boxBg->c);
		p.setPen(QPen(st::windowSubTextFg->c, 1.0));
		p.drawPath(path);

		const int count = int(state->items.size());
		const int textMaxW = std::max(60, r.width() - undoBtn->width() - style::ConvertScale(28));
		p.setFont(st::semiboldFont);
		p.setPen(st::windowFg->c);
		const QString msg = (count <= 1)
			? u"Удалено — отмена %1 сек..."_q.arg(state->remainingSec)
			: u"Удалено (%1) — отмена %2 сек..."_q.arg(count).arg(state->remainingSec);
		p.drawText(
			QRect(style::ConvertScale(14), 0, textMaxW, r.height()),
			Qt::AlignLeft | Qt::AlignVCenter,
			p.fontMetrics().elidedText(msg, Qt::ElideRight, textMaxW));
	}, bar->lifetime());

	auto *timer = new QTimer(bar);
	state->timer = timer;
	timer->setInterval(1000);
	QObject::connect(timer, &QTimer::timeout, bar, [=] {
		--state->remainingSec;
		if (state->remainingSec <= 0) {
			commitDeleteNow();
		} else if (state->bar) {
			reposition();
			state->bar->update();
		}
	});
	timer->start();

	bar->show();
	reposition();
	return true;
}

} // namespace MediaTok
