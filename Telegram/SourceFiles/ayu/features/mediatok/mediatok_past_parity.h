// This is part of MediaTok Desktop — Full Past-Updates Parity Suite (iOS b3861..b3880 -> Windows Build #56).
#pragma once

#include "base/basic_types.h"

#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QImage>

#include <optional>
#include <utility>
#include <vector>

class PeerData;
class QPainter;
class QRect;

namespace Dialogs {
class Key;
} // namespace Dialogs

namespace Ui {
struct BubblePattern;
struct SimpleBubble;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace MediaTok {

// ============================================================================
// 1. Chat Aesthetics Studio (Apple & Google OKLCH Bubbles, Mesh Wallpapers,
//    Custom Themes + `mt-theme://` Share Codes, Contrast Guard, Personal Header Colors)
// ============================================================================

[[nodiscard]] bool IsBubbleAestheticsActive();
[[nodiscard]] QString ActiveBubbleAestheticsSummary();
[[nodiscard]] const Ui::BubblePattern *ActiveAestheticBubblePattern(
	QSize viewportSize,
	bool outbg,
	bool isDarkTheme,
	std::optional<QColor> *outAverage = nullptr);

[[nodiscard]] bool HasMeshGradientWallpaper();
[[nodiscard]] QImage MeshGradientWallpaperForSize(QSize targetSize);
[[nodiscard]] QString MeshGradientWallpaperSummary();

[[nodiscard]] bool HasPersonalProfileHeaderColors(bool isMyProfile);
[[nodiscard]] std::pair<QColor, QColor> PersonalProfileHeaderColors(bool isMyProfile);
[[nodiscard]] QColor ReadableTextColorOver(const QColor &top, const QColor &bottom);

void ShowChatAestheticsStudioBox(
	not_null<Window::SessionController*> controller,
	PeerData *peer = nullptr);
void ShowCustomThemeCreatorBox(
	not_null<Window::SessionController*> controller,
	const QString &editThemeId = QString());
void ShowPersonalProfileColorsBox(
	not_null<Window::SessionController*> controller);

// ============================================================================
// 2. Top-Lock Pinned Chats ("Зафиксировать сверху")
// ============================================================================

[[nodiscard]] bool IsDialogTopLocked(int64 accountUserId, int64 dialogId);
[[nodiscard]] bool ToggleDialogTopLocked(int64 accountUserId, int64 dialogId);
[[nodiscard]] std::vector<int64> OrderedTopLockedDialogs(int64 accountUserId);
void EnforceTopLockedOrder(
	int64 accountUserId,
	std::vector<Dialogs::Key> &data,
	int32 filterId,
	bool isUserReorder);
void ShowTopLockedChatsManagerBox(
	not_null<Window::SessionController*> controller);

// ============================================================================
// 3. Discord Profile Banner Effects (10 FX), Avatar Frames (8 Frames) & Duo Badge
// ============================================================================

[[nodiscard]] QString PeerBannerEffectId(not_null<const PeerData*> peer);
void SetPeerBannerEffectId(int64 dialogId, const QString &effectId);
[[nodiscard]] QString PeerAvatarFrameId(not_null<const PeerData*> peer);
void SetPeerAvatarFrameId(int64 dialogId, const QString &frameId);
[[nodiscard]] QString PeerDuoPartner(not_null<const PeerData*> peer);
[[nodiscard]] QString PeerDuoLabel(not_null<const PeerData*> peer);
void SetPeerDuoBadge(int64 dialogId, const QString &username, const QString &label);
[[nodiscard]] QString PeerSecondPhone(not_null<const PeerData*> peer);
void SetPeerSecondPhone(int64 dialogId, const QString &secondPhone);

void PaintProfileBannerEffect(
	QPainter &p,
	const QRect &rect,
	const QString &effectId);
void PaintProfileAvatarFrame(
	QPainter &p,
	const QRect &avatarRect,
	const QString &frameId);
void ShowDiscordEffectsStudioBox(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);

// ============================================================================
// 4. Per-Item Profile Menu Visibility (b3874/b3877/b3878) & RAM Cache Purger
// ============================================================================

[[nodiscard]] bool IsCryptoProfileActionsHidden();
void SetCryptoProfileActionsHidden(bool hidden);
[[nodiscard]] bool IsCollapsedNftGiftsMenuEnabled();
void SetCollapsedNftGiftsMenuEnabled(bool enabled);
[[nodiscard]] bool IsPromptInjectionContextHidden();
void SetPromptInjectionContextHidden(bool hidden);

[[nodiscard]] int64 PurgeMediaTokRamCaches();
void RegisterAestheticsCachePurger(Fn<void()> purger);

void ShowProfileMenuAndRamBox(
	not_null<Window::SessionController*> controller);

} // namespace MediaTok
