// This is part of MediaTok Desktop.
#pragma once

#include "api/api_common.h"
#include "base/basic_types.h"
#include "data/data_types.h"
#include "dialogs/dialogs_key.h"

#include <QtCore/QByteArray>
#include <QtCore/QSize>
#include <QtCore/QString>

#include <memory>
#include <optional>
#include <vector>

class HistoryItem;
class PeerData;
class QColor;
class QImage;
class QPainter;
class QRect;

namespace Main {
class Session;
} // namespace Main

namespace style {
struct SettingsButton;
} // namespace style

namespace Ui {
class SettingsButton;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace MediaTok {

void AskGemini(
	not_null<Main::Session*> session,
	const QString &prompt,
	Fn<void(QString answer, QString error)> callback,
	const QByteArray &mediaBytes = {},
	const QString &mimeType = u"image/jpeg"_q);

void TestGeminiApi(not_null<Window::SessionController*> controller);

void FetchGeminiModels(
	not_null<Window::SessionController*> controller,
	Fn<void(std::vector<QString> models, QString error)> callback);

void AskGeminiAboutItem(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);

[[nodiscard]] bool CanTranscribeMedia(HistoryItem *item);
void TranscribeMediaWithGemini(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);

void ShowHelpBox(not_null<Window::SessionController*> controller);
void ShowFeatureShowcaseBox(not_null<Window::SessionController*> controller);

void DeleteMyMessagesInPeer(
	not_null<PeerData*> peer,
	Window::SessionController *controller = nullptr,
	Fn<void(int deletedCount)> onDone = nullptr,
	int maxCount = 0,
	TimeId sinceDate = 0);

void DeleteMyMessagesEverywhere(
	not_null<Window::SessionController*> controller);

void WipeIncomingPeerHistory(not_null<PeerData*> peer);

void CheckAutoDeleteIncoming(not_null<HistoryItem*> item);
void CheckAutoDeleteOutgoing(not_null<HistoryItem*> item);

[[nodiscard]] std::optional<int> ParseDurationSeconds(const QString &raw);
[[nodiscard]] QString FormatDurationShort(int seconds);

[[nodiscard]] bool HandleOutgoingText(
	not_null<Window::SessionController*> controller,
	Api::MessageToSend &message);

[[nodiscard]] bool CanResendAsCircle(HistoryItem *item);

void ResendItemAsCircle(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);

void ResendItemAsGif(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);

[[nodiscard]] bool HasYtDlpTool();
[[nodiscard]] bool HasFfmpegTool();
void DownloadVideoTools(
	not_null<Window::SessionController*> controller,
	Fn<void()> onUpdated = nullptr);

[[nodiscard]] QString VoicemodPresetName(int preset);
constexpr int kVoicemodPresetCount = 8;

[[nodiscard]] bool CanSearchUserMessagesInChat(
	const Dialogs::Key &chat,
	not_null<PeerData*> targetUser);

void SearchUserMessagesInChat(
	not_null<Window::SessionController*> controller,
	const Dialogs::Key &chat,
	not_null<PeerData*> targetUser);

[[nodiscard]] int64 VisualDialogId(not_null<const PeerData*> peer);
[[nodiscard]] const QString *VisualNamePtr(not_null<const PeerData*> peer);
[[nodiscard]] int VisualBadgeMode(not_null<const PeerData*> peer);
[[nodiscard]] DocumentId VisualEmojiStatusId(not_null<const PeerData*> peer);
void SetVisualEmojiStatusId(int64 dialogId, DocumentId docId);
[[nodiscard]] std::vector<QString> ResolveVisualUsernames(
	not_null<const PeerData*> peer,
	const QString &legacySelfRaw);
[[nodiscard]] bool IsVisualOnlyUsername(
	not_null<const PeerData*> peer,
	const QString &username,
	const QString &legacySelfRaw);
[[nodiscard]] bool HasVisualAvatar(not_null<const PeerData*> peer);
[[nodiscard]] std::shared_ptr<QImage> VisualUserpicShared(
	not_null<const PeerData*> peer);
[[nodiscard]] uint64 VisualAvatarCacheKey(not_null<const PeerData*> peer);
[[nodiscard]] bool IsVisualAvatarPhotoId(PhotoId id);
[[nodiscard]] PhotoData *VisualAvatarVideoPhoto(not_null<PeerData*> peer);
void CheckGlobal4kAvatarForPeer(not_null<PeerData*> peer);
void PublishGlobal4kAvatarForPeer(
	not_null<PeerData*> peer,
	const QImage &image,
	const QString &videoPath = QString());
void OpenVisualAvatar4k(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);
void ShowVisualProfileBox(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);

void DecodeIncomingPremiumEmojis(TextWithEntities &text);

[[nodiscard]] int CurrentWindowsBuildNumber();
[[nodiscard]] bool AutoUpdateEnabled();
void SetAutoUpdateEnabled(bool enabled);
[[nodiscard]] bool SilentAutoUpdateEnabled();
void SetSilentAutoUpdateEnabled(bool enabled);
void ScheduleStartupUpdateCheck(
	not_null<Window::SessionController*> controller);
void CheckForUpdates(
	not_null<Window::SessionController*> controller,
	bool silentIfUpToDate = false);
void ShowUpdateCenterBox(
	not_null<Window::SessionController*> controller);

[[nodiscard]] int CheckmarkStyleMode();
[[nodiscard]] QString CheckmarkStyleSummary();
[[nodiscard]] bool PaintCustomCheckmark(
	QPainter &p,
	const QRect &rect,
	bool isRead,
	const QColor &color,
	Main::Session *session = nullptr);
void ShowCheckmarkStudioBox(
	not_null<Window::SessionController*> controller);

// Design Studio: Liquid Glass, 4K Uncompressed Wallpapers, Call Rating & Character Counter
[[nodiscard]] int LiquidGlassStyleMode(); // 0 = off, 1 = frosted, 2 = clear liquid glass
void SetLiquidGlassStyleMode(int mode);
[[nodiscard]] std::optional<QColor> LiquidGlassTintColor();
void PaintLiquidGlassSurface(
	QPainter &p,
	const QRect &rect,
	const QColor &baseBg,
	bool drawBottomHairline = true);
[[nodiscard]] bool HasUncompressed4kWallpaper(PeerData *peer = nullptr);
[[nodiscard]] QImage Uncompressed4kWallpaperForSize(
	QSize targetSize,
	PeerData *peer = nullptr);
[[nodiscard]] QString Wallpaper4kSummary();
void ShowWallpaper4kStudioBox(
	not_null<Window::SessionController*> controller,
	PeerData *peer = nullptr);
[[nodiscard]] bool SuppressCallRatingPrompt();
void SetSuppressCallRatingPrompt(bool suppress);
[[nodiscard]] bool ComposerCharCounterEnabled();
void SetComposerCharCounterEnabled(bool enabled);
void ShowDesignStudioBox(
	not_null<Window::SessionController*> controller);

// 4K Profile Banner (Own & Other Profiles)
[[nodiscard]] bool HasVisualBanner4k(not_null<const PeerData*> peer);
[[nodiscard]] QImage VisualBanner4kImage(
	not_null<const PeerData*> peer,
	QSize targetSize);
[[nodiscard]] int VisualBannerCropMode(int64 dialogId); // 0 = center, 1 = top, 2 = blur-fit
void SetVisualBannerCropMode(int64 dialogId, int cropMode);
[[nodiscard]] QString VisualBannerFilePath(int64 dialogId);
[[nodiscard]] QString SaveVisualBanner4kFile(
	const QString &sourcePath,
	int64 dialogId,
	QSize *outDimensions = nullptr,
	QString *outError = nullptr);
void ClearVisualBanner4k(not_null<PeerData*> peer);
void ApplyRemoteBannerUrlForPeer(
	not_null<PeerData*> peer,
	const QString &bannerUrl);

// Profile Constructor, Multi-Templates (`mt-profile-tpl://`) & Settings Tab Toggles
[[nodiscard]] bool IsProfileElementHidden(const QString &key, bool isOwnProfile);
void SetProfileElementHidden(const QString &key, bool hidden);
[[nodiscard]] bool IsProfileButtonsTempRevealed();
void ToggleProfileButtonsTempReveal(Window::SessionController *controller = nullptr);
void ResetAllProfileElementsVisible();
[[nodiscard]] QString ProfileConstructorSummary();
void ShowProfileConstructorBox(
	not_null<Window::SessionController*> controller);
void ShowProfileTemplatesManagerBox(
	not_null<Window::SessionController*> controller);

[[nodiscard]] bool IsSettingsMainRowHidden(const QString &rowKey);
void SetSettingsMainRowHidden(const QString &rowKey, bool hidden);
void ResetAllSettingsMainRowsVisible();
[[nodiscard]] rpl::producer<bool> SettingsMainRowShownValue(const QString &rowKey);
[[nodiscard]] QString SettingsTabTogglesSummary();
void ShowSettingsTabTogglesBox(
	not_null<Window::SessionController*> controller);

// Mass Delete Own Messages (with Stop Pill, Exact Duration & Log) + 5s Undo Delete
void ShowMassDeleteOwnMessagesBox(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	MsgId topicRootId = MsgId(0));
void ShowMassDeleteLogBox(
	not_null<Window::SessionController*> controller);
[[nodiscard]] bool UndoDeleteBarEnabled();
void SetUndoDeleteBarEnabled(bool enabled);
[[nodiscard]] bool ScheduleDeleteWithUndoBar(
	not_null<Main::Session*> session,
	const MessageIdsList &ids,
	bool revoke);

[[nodiscard]] int CustomSectionIconCount();
void BindSectionCustomIcon(
	Ui::SettingsButton *button,
	const QString &sectionKey,
	const style::SettingsButton *st = nullptr);
void ShowSectionIconStudioBox(
	not_null<Window::SessionController*> controller);

[[nodiscard]] std::optional<int64> ParseDurationMs(const QString &raw);
[[nodiscard]] QString FormatDurationMs(int64 ms);
[[nodiscard]] int64 AutoDeleteOutgoingMs(int64 dialogId);
void SetAutoDeleteOutgoingMs(int64 dialogId, int64 ms);
void ClearAllAutoDeleteOutgoingTimers();
[[nodiscard]] int ActiveAutoDeleteTimerCount();
void ShowAutoDeleteTimerBox(
	not_null<Window::SessionController*> controller,
	PeerData *targetPeer = nullptr);
void ShowShadowIgnoreManagerBox(
	not_null<Window::SessionController*> controller);

[[nodiscard]] bool MessageHasLinks(HistoryItem *item);
void ShowPhishingInspectorBox(
	not_null<Window::SessionController*> controller,
	HistoryItem *item);

} // namespace MediaTok
