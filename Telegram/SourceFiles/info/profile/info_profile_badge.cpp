/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "info/profile/info_profile_badge.h"

#include "data/stickers/data_custom_emoji.h"
#include "data/data_changes.h"
#include "data/data_emoji_statuses.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "info/profile/info_profile_emoji_status_panel.h"
#include "info/profile/info_profile_values.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/text/text_custom_emoji.h"
#include "ui/widgets/buttons.h"
#include "ui/painter.h"
#include "ui/power_saving.h"

#include "styles/style_info.h"

// AyuGram includes
#include "ayu/ayu_settings.h"
#include "ayu/features/mediatok/mediatok_wave26_27.h"
#include "styles/style_ayu_icons.h"

#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtGui/QFontMetrics>
#include <QtGui/QImageReader>
#include <QtGui/QPixmap>
#include <QtGui/QPixmapCache>


namespace Info::Profile {
namespace {

[[nodiscard]] QPixmap LoadCustomBadgePixmap(const QString &path, int maxLogicalHeight) {
	if (path.isEmpty() || maxLogicalHeight <= 0) {
		return QPixmap();
	}
	const auto dpr = style::DevicePixelRatio();
	const auto maxPx = maxLogicalHeight * dpr;
	const auto fi = QFileInfo(path);
	if (!fi.exists() || !fi.isFile() || fi.size() <= 0 || fi.size() > 4 * 1024 * 1024) {
		return QPixmap();
	}
	const auto cacheKey = u"mt_badge_%1_%2_%3_%4"_q
		.arg(path)
		.arg(fi.lastModified().toMSecsSinceEpoch())
		.arg(maxPx)
		.arg(dpr);
	QPixmap cached;
	if (QPixmapCache::find(cacheKey, &cached)) {
		return cached;
	}
	QImageReader reader(path);
	reader.setAutoTransform(true);
	const auto origSize = reader.size();
	if (origSize.isValid() && (origSize.width() > 4096 || origSize.height() > 4096)) {
		const auto scaled = origSize.scaled(maxPx * 2, maxPx, Qt::KeepAspectRatio);
		if (scaled.isValid() && !scaled.isEmpty()) {
			reader.setScaledSize(scaled);
		}
	}
	const auto img = reader.read();
	if (img.isNull()) {
		return QPixmap();
	}
	const auto target = img.size().scaled(maxPx * 2, maxPx, Qt::KeepAspectRatio);
	if (!target.isValid() || target.isEmpty()) {
		return QPixmap();
	}
	auto result = QPixmap::fromImage(
		img.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
	result.setDevicePixelRatio(dpr);
	QPixmapCache::insert(cacheKey, result);
	return result;
}

[[nodiscard]] bool HasPremiumClick(const Badge::Content &content) {
	return content.badge == BadgeType::Premium
		|| (content.badge == BadgeType::Verified && content.emojiStatusId)
		|| (content.badge == BadgeType::Extera)
		|| (content.badge == BadgeType::ExteraSupporter)
		|| (content.badge == BadgeType::ExteraCustom);
}

} // namespace

Badge::Badge(
	not_null<QWidget*> parent,
	const style::InfoPeerBadge &st,
	not_null<Main::Session*> session,
	rpl::producer<Content> content,
	EmojiStatusPanel *emojiStatusPanel,
	Fn<bool()> animationPaused,
	int customStatusLoopsLimit,
	base::flags<BadgeType> allowed)
: _parent(parent)
, _st(st)
, _session(session)
, _emojiStatusPanel(emojiStatusPanel)
, _customStatusLoopsLimit(customStatusLoopsLimit)
, _allowed(allowed)
, _animationPaused(std::move(animationPaused)) {
	std::move(
		content
	) | rpl::on_next([=](Content content) {
		setContent(content);
	}, _lifetime);
}

Badge::~Badge() = default;

Ui::RpWidget *Badge::widget() const {
	return _view.data();
}

void Badge::setContent(Content content) {
	if (content.badge == BadgeType::MediaTokCustom
		&& !(_allowed & BadgeType::MediaTokCustom)) {
		content.badge = content.fallbackBadge;
		content.emojiStatusId = content.fallbackEmojiStatusId;
		content.customText.clear();
		content.customColor.clear();
		content.customPngPath.clear();
	}
	if (content.badge == BadgeType::MediaTokCustom
		&& content.customText.trimmed().isEmpty()
		&& LoadCustomBadgePixmap(
			content.customPngPath,
			std::max(12, st::normalFont->height - 2)).isNull()) {
		content.badge = content.fallbackBadge;
		content.emojiStatusId = content.fallbackEmojiStatusId;
		content.customText.clear();
		content.customColor.clear();
		content.customPngPath.clear();
	}
	if (!(_allowed & content.badge)
		|| (!_session->premiumBadgesShown()
			&& content.badge == BadgeType::Premium)) {
		content.badge = BadgeType::None;
	}
	if (!(_allowed & content.badge)) {
		content.badge = BadgeType::None;
	}
	if (_content == content) {
		return;
	}
	_content = content;
	_emojiStatus = nullptr;
	_view.destroy();
	if (_content.badge == BadgeType::None) {
		_updated.fire({});
		return;
	}
	_view.create(_parent);
	_view->setAccessibleName([&] {
		switch (_content.badge) {
		case BadgeType::Verified:
			return tr::lng_sr_verified_badge(tr::now);
		case BadgeType::BotVerified:
			return tr::lng_sr_bot_verified_badge(tr::now);
		default:
		case BadgeType::Premium:
			if (_content.emojiStatusId) {
				return tr::lng_profile_bot_emoji_status_access(tr::now);
			}
			return tr::lng_premium_summary_title(tr::now);
		case BadgeType::Scam:
			return tr::lng_scam_badge(tr::now);
		case BadgeType::Fake:
			return tr::lng_fake_badge(tr::now);
		case BadgeType::Direct:
			return tr::lng_direct_badge(tr::now);
		case BadgeType::MediaTokCustom:
			return _content.customText.isEmpty()
				? u"MediaTok"_q
				: _content.customText;
		}
		Unexpected("badge type");
	}());
	_view->show();
	switch (_content.badge) {
	case BadgeType::ExteraCustom:
	case BadgeType::Verified:
	case BadgeType::BotVerified:
	case BadgeType::Premium: {
		const auto id = _content.emojiStatusId;
		const auto emoji = id
			? (Data::FrameSizeFromTag(sizeTag())
				/ style::DevicePixelRatio())
			: 0;
		const auto &style = st();
		const auto icon = (_content.badge == BadgeType::Verified)
			? &style.verified
			: id
			? nullptr
			: &style.premium;
		const auto iconForeground = (_content.badge == BadgeType::Verified)
			? &style.verifiedCheck
			: nullptr;
		if (id) {
			_emojiStatus = _session->data().customEmojiManager().create(
				Data::EmojiStatusCustomId(id),
				[raw = _view.data()] { raw->update(); },
				sizeTag());
			if (_content.badge == BadgeType::BotVerified) {
				_emojiStatus = MakeWrappedEmoji<Ui::Text::FirstFrameEmoji>(
					std::move(_emojiStatus));
			} else if (_customStatusLoopsLimit > 0) {
				_emojiStatus = MakeWrappedEmoji<Ui::Text::LimitedLoopsEmoji>(
					std::move(_emojiStatus),
					_customStatusLoopsLimit);
			}
		}
		const auto width = emoji + (icon ? icon->width() : 0);
		const auto height = std::max(emoji, icon ? icon->height() : 0);
		_view->resize(width, height);
		_view->paintRequest(
		) | rpl::on_next([=, check = _view.data()]{
			if (_emojiStatus) {
				auto args = Ui::Text::CustomEmoji::Context{
					.textColor = style.premiumFg->c,
					.now = crl::now(),
					.paused = ((_animationPaused && _animationPaused())
						|| On(PowerSaving::kEmojiStatus)),
				};
				if (!_emojiStatusPanel
					|| !_emojiStatusPanel->paintBadgeFrame(check)) {
					Painter p(check);
					_emojiStatus->paint(p, args);
				}
			}
			if (icon) {
				auto p = Painter(check);
				if (_overrideSt && !iconForeground) {
					icon->paint(
						p,
						emoji,
						0,
						check->width(),
						_overrideSt->premiumFg->c);
				} else {
					icon->paint(p, emoji, 0, check->width());
				}
				if (iconForeground) {
					if (_overrideSt) {
						iconForeground->paint(
							p,
							emoji,
							0,
							check->width(),
							_overrideSt->premiumFg->c);
					} else {
						iconForeground->paint(p, emoji, 0, check->width());
					}
				}
			}
		}, _view->lifetime());
	} break;
	case BadgeType::Scam:
	case BadgeType::Fake:
	case BadgeType::Direct: {
		const auto type = (_content.badge == BadgeType::Direct)
			? Ui::TextBadgeType::Direct
			: (_content.badge == BadgeType::Fake)
			? Ui::TextBadgeType::Fake
			: Ui::TextBadgeType::Scam;
		const auto size = Ui::TextBadgeSize(type);
		const auto skip = st::infoVerifiedCheckPosition.x();
		_view->resize(
			size.width() + 2 * skip,
			size.height() + 2 * skip);
		_view->paintRequest(
		) | rpl::on_next([=, badge = _view.data()]{
			Painter p(badge);
			Ui::DrawTextBadge(
				type,
				p,
				badge->rect().marginsRemoved({ skip, skip, skip, skip }),
				badge->width(),
				_overrideSt
					? _overrideSt->premiumFg
					: (type == Ui::TextBadgeType::Direct
						? st::windowSubTextFg
						: st::attentionButtonFg));
			}, _view->lifetime());
	} break;
	case BadgeType::Extera:
	case BadgeType::ExteraSupporter: {
		const auto icon = (_content.badge == BadgeType::Extera
							   ? &st::infoExteraOfficialBadge
							   : &st::infoExteraSupporterBadge);
		const auto skip = st::infoVerifiedCheckPosition.x();
		_view->resize(
			icon->width() + skip,
			icon->height());
		_view->paintRequest(
		) | rpl::on_next([=, check = _view.data()]{
			Painter p(check);
			if (_overrideSt) {
				icon->paint(p, skip, 0, check->width(), _overrideSt->premiumFg->c);
			} else {
				icon->paint(p, skip, 0, check->width());
			}
		}, _view->lifetime());
	} break;
	case BadgeType::MediaTokCustom: {
		const auto skip = st::infoVerifiedCheckPosition.x();
		QColor pillBg(_content.customColor);
		if (!pillBg.isValid()) {
			pillBg = QColor(u"#2AABEE"_q);
		}
		const auto iconMaxH = std::max(12, st::normalFont->height - 2);
		const auto pngIcon = LoadCustomBadgePixmap(_content.customPngPath, iconMaxH);
		const auto iconLogicalSize = pngIcon.isNull()
			? QSize()
			: (pngIcon.size() / std::max(1.0, pngIcon.devicePixelRatio()));
		auto font = st::semiboldFont->f;
		const auto basePx = (font.pixelSize() > 0) ? font.pixelSize() : st::semiboldFont->height;
		font.setPixelSize(std::max(10, basePx - 2));
		const QFontMetrics fm(font);
		const auto maxTextW = 140;
		const auto badgeText = _content.customText.isEmpty()
			? QString()
			: fm.elidedText(_content.customText, Qt::ElideRight, maxTextW);
		const auto padH = 6;
		const auto iconW = iconLogicalSize.width();
		const auto iconH = iconLogicalSize.height();
		const auto gap = (!pngIcon.isNull() && !badgeText.isEmpty()) ? 4 : 0;
		const auto textW = badgeText.isEmpty() ? 0 : fm.horizontalAdvance(badgeText);
		const auto pillW = std::max(18, padH * 2 + iconW + gap + textW);
		const auto pillH = std::max(18, std::max(iconH + 4, fm.height() + 4));
		_view->resize(pillW + 2 * skip, pillH + 2);
		const auto luma = (0.299 * pillBg.red() + 0.587 * pillBg.green() + 0.114 * pillBg.blue());
		const QColor textFg = (luma > 160.0) ? QColor(Qt::black) : QColor(Qt::white);
		_view->paintRequest(
		) | rpl::on_next([=, badge = _view.data()]{
			Painter p(badge);
			PainterHighQualityEnabler hq(p);
			const QRectF pillRect(skip, 1, pillW, pillH);
			p.setPen(Qt::NoPen);
			p.setBrush(pillBg);
			p.drawRoundedRect(pillRect, pillH / 2.0, pillH / 2.0);
			auto curX = skip + padH;
			if (!pngIcon.isNull()) {
				const auto iconY = 1 + (pillH - iconH) / 2;
				p.drawPixmap(QPoint(curX, iconY), pngIcon);
				curX += iconW + gap;
			}
			if (!badgeText.isEmpty()) {
				p.setFont(font);
				p.setPen(textFg);
				p.drawText(
					QRect(curX, 1, textW + 2, pillH),
					Qt::AlignVCenter | Qt::AlignLeft,
					badgeText);
			}
		}, _view->lifetime());
	} break;
	}

	if (!HasPremiumClick(_content) || !_premiumClickCallback) {
		_view->setAttribute(Qt::WA_TransparentForMouseEvents);
	} else {
		_view->setClickedCallback(_premiumClickCallback);
	}

	_updated.fire({});
}

void Badge::setPremiumClickCallback(Fn<void()> callback) {
	_premiumClickCallback = std::move(callback);
	if (_view && HasPremiumClick(_content)) {
		if (!_premiumClickCallback) {
			_view->setAttribute(Qt::WA_TransparentForMouseEvents);
		} else {
			_view->setAttribute(Qt::WA_TransparentForMouseEvents, false);
			_view->setClickedCallback(_premiumClickCallback);
		}
	}
}

void Badge::setOverrideStyle(const style::InfoPeerBadge *st) {
	const auto was = _content;
	_overrideSt = st;
	_content = {};
	setContent(was);
}

rpl::producer<> Badge::updated() const {
	return _updated.events();
}

void Badge::move(int left, int top, int bottom) {
	if (!_view) {
		return;
	}
	const auto &style = st();
	const auto star = !_emojiStatus
		&& (_content.badge == BadgeType::Premium
			|| _content.badge == BadgeType::Verified);
	const auto fake = !_emojiStatus && !star;
	const auto skip = fake ? 0 : style.position.x();
	const auto badgeLeft = left + skip;
	const auto badgeTop = top
		+ (star
			? style.position.y()
			: (bottom - top - _view->height()) / 2);
	_view->moveToLeft(badgeLeft, badgeTop);
}

const style::InfoPeerBadge &Badge::st() const {
	return _overrideSt ? *_overrideSt : _st;
}

Data::CustomEmojiSizeTag Badge::sizeTag() const {
	using SizeTag = Data::CustomEmojiSizeTag;
	const auto &style = st();
	return (style.sizeTag == 2)
		? SizeTag::Isolated
		: (style.sizeTag == 1)
		? SizeTag::Large
		: SizeTag::Normal;
}

rpl::producer<Badge::Content> BadgeContentForPeer(not_null<PeerData*> peer) {
	const auto statusOnlyForPremium = peer->isUser();
	return rpl::combine(
		BadgeValue(peer),
		ShownEmojiStatusIdValue(peer),
		AyuSettings::getInstance().visualProfilesRevisionValue()
	) | rpl::map([=](BadgeType badge, EmojiStatusId emojiStatusId, int) {
		Badge::Content base;
		if (emojiStatusId.collectible && (badge == BadgeType::Verified)) {
			base = Badge::Content{ BadgeType::Premium, emojiStatusId };
		} else {
			if (badge == BadgeType::Verified) {
				badge = BadgeType::None;
			}
			if (statusOnlyForPremium && badge != BadgeType::Premium) {
				emojiStatusId = EmojiStatusId();
			} else if (emojiStatusId && badge == BadgeType::None) {
				badge = BadgeType::Premium;
			}
			base = Badge::Content{ badge, emojiStatusId };
		}
		if (const auto custom = MediaTok::CustomBadgeForPeer(peer)) {
			return Badge::Content{
				.badge = BadgeType::MediaTokCustom,
				.emojiStatusId = EmojiStatusId(),
				.fallbackBadge = base.badge,
				.fallbackEmojiStatusId = base.emojiStatusId,
				.customText = custom->text,
				.customColor = custom->color,
				.customPngPath = custom->pngPath,
			};
		}
		return base;
	});
}

rpl::producer<Badge::Content> VerifiedContentForPeer(
		not_null<PeerData*> peer) {
	return BadgeValue(peer) | rpl::map([=](BadgeType badge) {
		if (badge != BadgeType::Verified) {
			badge = BadgeType::None;
		}
		return Badge::Content{ badge };
	});
}

rpl::producer<Badge::Content> BotVerifyBadgeForPeer(
		not_null<PeerData*> peer) {
	return peer->session().changes().peerFlagsValue(
		peer,
		Data::PeerUpdate::Flag::VerifyInfo
	) | rpl::map([=] {
		const auto info = peer->botVerifyDetails();
		return Badge::Content{
			.badge = info ? BadgeType::BotVerified : BadgeType::None,
			.emojiStatusId = { info ? info->iconId : DocumentId() },
		};
	});
}

} // namespace Info::Profile
