// This is part of MediaTok Desktop — Full Past-Updates Parity Suite (iOS b3861..b3880 -> Windows Build #56).
#include "ayu/features/mediatok/mediatok_past_parity.h"

#include "ayu/features/mediatok/mediatok_features.h"
#include "ayu/features/mediatok/mediatok_waves.h"
#include "ayu/utils/telegram_helpers.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "dialogs/dialogs_entry.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "styles/style_boxes.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_passcode_box.h"
#include "styles/style_settings.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/chat/message_bubble.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QUuid>
#include <QtGui/QClipboard>
#include <QtGui/QConicalGradient>
#include <QtGui/QGuiApplication>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtGui/QRadialGradient>
#include <QtWidgets/QApplication>
#include <QtWidgets/QColorDialog>
#include <QtWidgets/QWidget>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace MediaTok {
namespace {

constexpr double kPi = 3.14159265358979323846;

[[nodiscard]] QString PastParityConfigPath() {
	return cWorkingDir() + u"tdata/mediatok_past_parity.json"_q;
}

[[nodiscard]] QJsonObject ReadJsonFileSafe(const QString &path) {
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) {
		return {};
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	return doc.isObject() ? doc.object() : QJsonObject{};
}

bool WriteJsonFileAtomic(const QString &path, const QJsonObject &obj) {
	QFileInfo fi(path);
	QDir().mkpath(fi.absolutePath());
	QSaveFile sf(path);
	if (!sf.open(QIODevice::WriteOnly)) {
		return false;
	}
	const auto bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
	if (sf.write(bytes) != bytes.size()) {
		sf.cancelWriting();
		return false;
	}
	return sf.commit();
}

void RepaintAllWindowsNow() {
	const auto widgets = QApplication::topLevelWidgets();
	for (auto *w : widgets) {
		if (w) {
			w->update();
		}
	}
}

// ============================================================================
// Perceptual OKLab / OKLCH Color Engine (1:1 port of MTChatAestheticsCore)
// ============================================================================

struct OklchColor {
	double l = 0.5;
	double c = 0.0;
	double h = 0.0;
};

[[nodiscard]] inline double SrgbToLinear(double x) {
	return (x <= 0.04045) ? (x / 12.92) : std::pow((x + 0.055) / 1.055, 2.4);
}

[[nodiscard]] inline double LinearToSrgb(double x) {
	const double clamped = std::clamp(x, 0.0, 1.0);
	return (clamped <= 0.0031308)
		? (12.92 * clamped)
		: (1.055 * std::pow(clamped, 1.0 / 2.4) - 0.055);
}

[[nodiscard]] double PerceptualLuminance(uint32 rgb) {
	const double r = SrgbToLinear(double((rgb >> 16) & 0xFF) / 255.0);
	const double g = SrgbToLinear(double((rgb >> 8) & 0xFF) / 255.0);
	const double b = SrgbToLinear(double(rgb & 0xFF) / 255.0);
	return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

[[nodiscard]] uint32 QColorToRgb24(const QColor &c) {
	return (uint32(c.red() & 0xFF) << 16)
		| (uint32(c.green() & 0xFF) << 8)
		| uint32(c.blue() & 0xFF);
}

[[nodiscard]] QColor Rgb24ToQColor(uint32 rgb, int alpha = 255) {
	return QColor(
		int((rgb >> 16) & 0xFF),
		int((rgb >> 8) & 0xFF),
		int(rgb & 0xFF),
		std::clamp(alpha, 0, 255));
}

[[nodiscard]] QString FormatHexRgb24(uint32 rgb) {
	return u"#%1"_q.arg(rgb & 0xFFFFFFu, 6, 16, QChar('0')).toUpper();
}

[[nodiscard]] std::optional<uint32> ParseHexRgb24(const QString &raw) {
	auto clean = raw.trimmed();
	if (clean.startsWith('#')) {
		clean = clean.mid(1);
	}
	if (clean.size() != 6) {
		return std::nullopt;
	}
	bool ok = false;
	const uint32 val = clean.toUInt(&ok, 16);
	return ok ? std::make_optional(val & 0xFFFFFFu) : std::nullopt;
}

[[nodiscard]] OklchColor RgbToOklch(uint32 rgb) {
	const double sr = double((rgb >> 16) & 0xFF) / 255.0;
	const double sg = double((rgb >> 8) & 0xFF) / 255.0;
	const double sb = double(rgb & 0xFF) / 255.0;

	const double r = SrgbToLinear(sr);
	const double g = SrgbToLinear(sg);
	const double b = SrgbToLinear(sb);

	const double l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b;
	const double m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b;
	const double s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b;

	const double l_ = std::cbrt(std::max(0.0, l));
	const double m_ = std::cbrt(std::max(0.0, m));
	const double s_ = std::cbrt(std::max(0.0, s));

	const double okL = 0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_;
	const double okA = 1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_;
	const double okB = 0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_;

	const double chroma = std::hypot(okA, okB);
	const double hue = (chroma < 1e-5) ? 0.0 : std::atan2(okB, okA);
	return OklchColor{ okL, chroma, hue };
}

[[nodiscard]] QRgb OklchToPremulArgb32(const OklchColor &color, double alpha) {
	const double clampedL = std::clamp(color.l, 0.0, 1.0);
	const double cosH = std::cos(color.h);
	const double sinH = std::sin(color.h);

	auto evalLinear = [&](double c) -> std::array<double, 3> {
		const double okA = c * cosH;
		const double okB = c * sinH;
		const double l_ = clampedL + 0.3963377774 * okA + 0.2158037573 * okB;
		const double m_ = clampedL - 0.1055613458 * okA - 0.0638541728 * okB;
		const double s_ = clampedL - 0.0894841775 * okA - 1.2914855480 * okB;
		const double l = l_ * l_ * l_;
		const double m = m_ * m_ * m_;
		const double s = s_ * s_ * s_;
		return {
			+4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
			-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
			-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s,
		};
	};
	auto inGamut = [](const std::array<double, 3> &rgb) {
		return rgb[0] >= 0.0 && rgb[0] <= 1.0
			&& rgb[1] >= 0.0 && rgb[1] <= 1.0
			&& rgb[2] >= 0.0 && rgb[2] <= 1.0;
	};

	const double targetC = std::max(0.0, color.c);
	auto rgb = evalLinear(targetC);
	if (!inGamut(rgb) && targetC > 1e-5) {
		double lo = 0.0;
		double hi = targetC;
		for (int i = 0; i < 8; ++i) {
			const double mid = 0.5 * (lo + hi);
			if (inGamut(evalLinear(mid))) {
				lo = mid;
			} else {
				hi = mid;
			}
		}
		rgb = evalLinear(lo);
	}

	const double a = std::clamp(alpha, 0.0, 1.0);
	const int r8 = std::clamp(int(std::round(LinearToSrgb(rgb[0]) * a * 255.0)), 0, 255);
	const int g8 = std::clamp(int(std::round(LinearToSrgb(rgb[1]) * a * 255.0)), 0, 255);
	const int b8 = std::clamp(int(std::round(LinearToSrgb(rgb[2]) * a * 255.0)), 0, 255);
	const int a8 = std::clamp(int(std::round(a * 255.0)), 0, 255);
	return qRgba(r8, g8, b8, a8);
}

[[nodiscard]] OklchColor InterpolateOklch(const std::vector<OklchColor> &stops, double rawT) {
	if (stops.empty()) {
		return {};
	}
	if (stops.size() == 1) {
		return stops[0];
	}
	const double t = std::clamp(rawT, 0.0, 1.0);
	const double scaled = t * double(stops.size() - 1);
	const int idx = std::clamp(int(std::floor(scaled)), 0, int(stops.size()) - 2);
	const double localT = scaled - double(idx);
	const double smoothT = localT * localT * (3.0 - 2.0 * localT);

	const auto &c0 = stops[idx];
	const auto &c1 = stops[idx + 1];
	const double l = c0.l + (c1.l - c0.l) * smoothT;
	const double c = c0.c + (c1.c - c0.c) * smoothT;
	double h = 0.0;
	if (c0.c < 1e-4) {
		h = c1.h;
	} else if (c1.c < 1e-4) {
		h = c0.h;
	} else {
		double dh = c1.h - c0.h;
		if (dh > kPi) dh -= 2.0 * kPi;
		else if (dh < -kPi) dh += 2.0 * kPi;
		h = c0.h + dh * smoothT;
	}
	return OklchColor{ l, c, h };
}

[[nodiscard]] QImage RenderOklchBubbleGradientImage(
		const std::vector<uint32> &stopsRgb,
		double angleDegrees,
		double alpha,
		double sheenStrength,
		int width,
		int height) {
	const auto valid = stopsRgb.empty()
		? std::vector<uint32>{ 0x2979FFu, 0x7056F5u }
		: stopsRgb;
	std::vector<OklchColor> oklchStops;
	oklchStops.reserve(valid.size());
	for (const uint32 rgb : valid) {
		oklchStops.push_back(RgbToOklch(rgb));
	}

	const int w = std::clamp(width, 16, 512);
	const int h = std::clamp(height, 16, 768);
	QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
	const double invW = 1.0 / double(w - 1);
	const double invH = 1.0 / double(h - 1);
	const double rad = angleDegrees * kPi / 180.0;
	const double dx = std::cos(rad);
	const double dy = std::sin(rad);
	const double halfSpan = std::max(1e-4, std::abs(dx) + std::abs(dy));

	for (int y = 0; y < h; ++y) {
		auto *line = reinterpret_cast<QRgb*>(img.scanLine(y));
		const double v = double(y) * invH;
		const double cy = v - 0.5;
		for (int x = 0; x < w; ++x) {
			const double u = double(x) * invW;
			const double cx = u - 0.5;
			const double proj = (cx * dx + cy * dy) / halfSpan + 0.5;
			const double bayer = double(((x & 1) << 1) | (y & 1)) * 0.25 - 0.375;
			const double ditheredT = std::clamp(proj + bayer * 0.0022, 0.0, 1.0);
			auto sample = InterpolateOklch(oklchStops, ditheredT);
			if (sheenStrength > 0.0005) {
				const double distTopLeft = std::hypot(u - 0.16, v - 0.12);
				const double sheen = std::max(0.0, 1.0 - distTopLeft * 1.35) * sheenStrength;
				sample.l = std::min(0.96, sample.l + sheen);
			}
			line[x] = OklchToPremulArgb32(sample, alpha);
		}
	}
	return img;
}

[[nodiscard]] QImage RenderOklchMeshWallpaperImage(
		const std::vector<uint32> &stopsRgb,
		double angleDegrees,
		int rawW = 320,
		int rawH = 560) {
	const auto valid = stopsRgb.empty()
		? std::vector<uint32>{ 0x2563EBu, 0x7C3AEDu, 0xDB2777u, 0x0F172Au }
		: std::vector<uint32>(
			stopsRgb.begin(),
			stopsRgb.begin() + std::min<size_t>(4, stopsRgb.size()));

	struct OklabPoint {
		double x = 0.5;
		double y = 0.5;
		double l = 0.5;
		double a = 0.0;
		double b = 0.0;
	};

	const double rad = angleDegrees * kPi / 180.0;
	const double cosA = std::cos(rad);
	const double sinA = std::sin(rad);
	auto rotatedAnchor = [&](double ox, double oy) -> std::pair<double, double> {
		return { 0.5 + (ox * cosA - oy * sinA), 0.5 + (ox * sinA + oy * cosA) };
	};

	std::vector<std::pair<double, double>> baseOffsets;
	switch (valid.size()) {
	case 1: baseOffsets = { { 0.0, 0.0 } }; break;
	case 2: baseOffsets = { { -0.42, -0.32 }, { 0.42, 0.36 } }; break;
	case 3: baseOffsets = { { -0.42, -0.36 }, { 0.44, -0.06 }, { -0.10, 0.44 } }; break;
	default: baseOffsets = { { -0.42, -0.38 }, { 0.44, -0.26 }, { -0.36, 0.40 }, { 0.42, 0.42 } }; break;
	}

	std::vector<OklabPoint> anchors;
	anchors.reserve(valid.size());
	for (size_t i = 0; i < valid.size(); ++i) {
		const auto lch = RgbToOklch(valid[i]);
		const auto off = baseOffsets[std::min(i, baseOffsets.size() - 1)];
		const auto pos = rotatedAnchor(off.first, off.second);
		anchors.push_back(OklabPoint{
			pos.first,
			pos.second,
			lch.l,
			lch.c * std::cos(lch.h),
			lch.c * std::sin(lch.h),
		});
	}

	static constexpr double kBayer4[16] = {
		0.0, 8.0, 2.0, 10.0,
		12.0, 4.0, 14.0, 6.0,
		3.0, 11.0, 1.0, 9.0,
		15.0, 7.0, 13.0, 5.0,
	};

	const int w = std::clamp(rawW, 32, 512);
	const int h = std::clamp(rawH, 32, 768);
	QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
	const double invW = 1.0 / double(w - 1);
	const double invH = 1.0 / double(h - 1);

	for (int y = 0; y < h; ++y) {
		auto *line = reinterpret_cast<QRgb*>(img.scanLine(y));
		const double v = double(y) * invH;
		const int bayerRow = (y & 3) * 4;
		const double waveX = std::sin(v * kPi * 1.35 + rad * 0.5) * 0.055;
		for (int x = 0; x < w; ++x) {
			const double u = double(x) * invW;
			const double waveY = std::cos(u * kPi * 1.25 - rad * 0.5) * 0.055;
			const double wu = u + waveX;
			const double wv = v + waveY;

			double sumW = 0.0;
			double sumL = 0.0;
			double sumA = 0.0;
			double sumB = 0.0;
			for (const auto &pt : anchors) {
				const double dx = wu - pt.x;
				const double dy = wv - pt.y;
				const double d2 = dx * dx + dy * dy + 0.085;
				const double weight = 1.0 / (d2 * d2);
				sumW += weight;
				sumL += pt.l * weight;
				sumA += pt.a * weight;
				sumB += pt.b * weight;
			}
			const double invSum = 1.0 / std::max(1e-9, sumW);
			const double bayer = (kBayer4[bayerRow + (x & 3)] / 16.0 - 0.5) * 0.0045;
			const double l = std::clamp(sumL * invSum + bayer, 0.01, 0.99);
			const double a = sumA * invSum;
			const double b = sumB * invSum;
			const double chroma = std::min(0.32, std::hypot(a, b));
			const double hue = (chroma < 1e-5) ? 0.0 : std::atan2(b, a);
			line[x] = OklchToPremulArgb32(OklchColor{ l, chroma, hue }, 1.0);
		}
	}
	return img;
}

// ============================================================================
// Style & Mesh Presets + Persistent State
// ============================================================================

struct BuiltinAestheticStyle {
	const char *id;
	const char *shortLabel;
	const char *title;
	const char *subtitle;
	std::vector<uint32> outgoingStops;
	uint32 accentRgb = 0x0A84FFu;
	uint32 incomingDarkRgb = 0x171922u;
	uint32 incomingLightRgb = 0xF4F6FBu;
	double angleDegrees = 135.0;
	double glassAlpha = 0.56;
	double sheenStrength = 0.024;
};

const std::vector<BuiltinAestheticStyle> &BuiltinStylesCatalog() {
	static const std::vector<BuiltinAestheticStyle> kStyles = {
		{ "off", "Стандарт", "Стандартная тема Telegram", "Базовые цвета текущей темы без обработки бабблов", {}, 0x0A84FFu, 0x1C1C22u, 0xFFFFFFu },
		{ "apple_sakura_sky", "Sakura & Sky", "Apple Sakura & Sky", "Небесно-голубой, чистый ирис и розовая сакура без серой дымки", { 0x218BFFu, 0x6266F5u, 0xD85098u }, 0x4C8DFFu, 0x171922u, 0xF4F6FBu },
		{ "apple_imessage", "iMessage", "Apple iMessage Blue", "Фирменный глубокий синий градиент с оптическим объёмом", { 0x309CFFu, 0x0A84FFu, 0x005EE6u }, 0x0A84FFu, 0x1C1C21u, 0xEFEFF4u },
		{ "apple_indigo_aurora", "Indigo Pro", "Apple Indigo Pro", "Спокойный полуночный индиго и мягкий фиолетовый тон", { 0x4568F2u, 0x5E5CE6u, 0x8A4FE0u }, 0x6E6BF2u, 0x181923u, 0xF3F4FAu },
		{ "apple_obsidian", "Obsidian", "Apple Titanium Obsidian", "Тёмный титановый минимализм, акцент на 4K-обоях", { 0x323540u, 0x23262Fu, 0x181A21u }, 0x64AEFFu, 0x14161Bu, 0xF2F4F8u },
		{ "google_gemini", "Gemini", "Google Gemini Aurora", "Перцептивный переход Google: сапфир, индиго и фламинго", { 0x2979FFu, 0x7056F5u, 0xC648D9u, 0xE04D8Au }, 0x6889FFu, 0x171922u, 0xF4F6FCu },
		{ "google_material_ocean", "Ocean", "Google Material Ocean", "Чистый лазурно-сапфировый градиент Material You", { 0x0999E2u, 0x2563EBu, 0x4945DFu }, 0x3898FFu, 0x161A22u, 0xF2F6FCu },
		{ "google_material_rose", "Blossom", "Google Material Blossom", "Тёплый рубиново-сакуровый тон без кислотного неона", { 0xB84586u, 0xCF4A72u, 0xDA5E56u }, 0xE86F9Au, 0x1D171Du, 0xFAF3F6u },
		{ "google_labs_mono", "Labs Mono", "Google Labs Monochrome", "Строгая графитовая эстетика Google Labs без лишних красок", { 0x262932u, 0x181A20u, 0x121317u }, 0x9AA0ACu, 0x141519u, 0xEFF2F7u },
	};
	return kStyles;
}

struct MeshWallpaperPreset {
	const char *id;
	const char *title;
	std::vector<uint32> stops;
	double angle = 150.0;
};

const std::vector<MeshWallpaperPreset> &MeshWallpaperPresets() {
	static const std::vector<MeshWallpaperPreset> kPresets = {
		{ "off", "Выключены (обычные или 4K-обои)", {}, 150.0 },
		{ "mesh_gemini_night", "Google Gemini Night Mesh", { 0x0F172Au, 0x1D4ED8u, 0x6D28D9u, 0xBE185Du }, 145.0 },
		{ "mesh_apple_aurora", "Apple Midnight Aurora", { 0x090D16u, 0x1E3A8Au, 0x312E81u, 0x0F766Eu }, 135.0 },
		{ "mesh_sakura_mist", "Apple Sakura Mist (Светлый)", { 0xEFF6FFu, 0xE0E7FFu, 0xFCE7F3u, 0xF3E8FFu }, 125.0 },
		{ "mesh_obsidian_silk", "Titanium Obsidian Silk", { 0x0B0C10u, 0x161922u, 0x232735u, 0x101218u }, 160.0 },
		{ "mesh_ocean_deep", "Material Ocean Deep", { 0x081426u, 0x0C4A6Eu, 0x1E40AFu, 0x111827u }, 150.0 },
		{ "mesh_labs_graphite", "Google Labs Graphite", { 0x121317u, 0x1B1D24u, 0x252830u, 0x0E0F12u }, 140.0 },
	};
	return kPresets;
}

struct CustomAestheticThemeEntry {
	QString id;
	QString title;
	std::vector<uint32> outgoingStops;
	double angleDegrees = 135.0;
	uint32 accentRgb = 0x4C8DFFu;
	uint32 incomingDarkRgb = 0x171922u;
	uint32 incomingLightRgb = 0xF4F6FBu;
	double glassAlpha = 0.56;
	double sheenStrength = 0.024;
};

struct PeerDiscordExtras {
	QString effectId = u"none"_q;
	QString frameId = u"none"_q;
	QString duoUsername;
	QString duoLabel;
	QString secondPhone;
};

struct PastParityState {
	bool loaded = false;
	int revision = 1;

	// 1. Chat Aesthetics
	QString activeBubbleStyleId = u"off"_q;
	QString bubbleMode = u"gradient"_q; // "gradient" or "glass"
	std::vector<CustomAestheticThemeEntry> customThemes;
	QString activeMeshPresetId = u"off"_q;
	std::vector<uint32> customMeshStops;
	double customMeshAngle = 145.0;

	// Personal profile header colors
	bool personalProfileColorEnabled = false;
	QString personalProfileColorScope = u"all"_q; // "my" or "all"
	uint32 personalProfileTopRgb = 0x2979FFu;
	uint32 personalProfileBottomRgb = 0x5E35B1u;

	// 2. Top-Lock Pins: accountId -> ordered peer/dialog IDs
	std::map<int64, std::vector<int64>> topLockedByAccount;

	// 3. Discord Profile FX, Avatar Frames, Duo & 2nd phone
	std::map<int64, PeerDiscordExtras> peerDiscord;

	// 4. Menu cleanup toggles
	bool hideCryptoProfileActions = false;
	bool collapseNftGiftsMenu = false;
	bool hidePromptInjectionContext = false;
};

PastParityState &State() {
	static PastParityState s;
	return s;
}

struct BubblePatternCacheSlot {
	QString key;
	QSize viewportSize;
	QImage baseTexture;
	std::unique_ptr<Ui::BubblePattern> pattern;
	QColor averageColor;
};

BubblePatternCacheSlot &OutgoingPatternSlot() {
	static BubblePatternCacheSlot slot;
	return slot;
}

BubblePatternCacheSlot &IncomingPatternSlot() {
	static BubblePatternCacheSlot slot;
	return slot;
}

struct MeshWallpaperCacheSlot {
	QString key;
	QImage baseMesh;
	QSize scaledSize;
	QImage scaled;
};

MeshWallpaperCacheSlot &MeshCache() {
	static MeshWallpaperCacheSlot slot;
	return slot;
}

std::vector<Fn<void()>> &ExternalPurgers() {
	static std::vector<Fn<void()>> list;
	return list;
}

void ClearAestheticsRuntimeCaches() {
	OutgoingPatternSlot().key.clear();
	OutgoingPatternSlot().baseTexture = QImage();
	OutgoingPatternSlot().pattern.reset();
	IncomingPatternSlot().key.clear();
	IncomingPatternSlot().baseTexture = QImage();
	IncomingPatternSlot().pattern.reset();
	MeshCache().key.clear();
	MeshCache().baseMesh = QImage();
	MeshCache().scaled = QImage();
	MeshCache().scaledSize = QSize();
}

void EnsureStateLoaded() {
	auto &s = State();
	if (s.loaded) {
		return;
	}
	s.loaded = true;
	const auto obj = ReadJsonFileSafe(PastParityConfigPath());
	if (obj.isEmpty()) {
		return;
	}
	s.activeBubbleStyleId = obj.value(u"activeBubbleStyleId"_q).toString(u"off"_q);
	s.bubbleMode = obj.value(u"bubbleMode"_q).toString(u"gradient"_q);
	s.activeMeshPresetId = obj.value(u"activeMeshPresetId"_q).toString(u"off"_q);
	s.customMeshAngle = obj.value(u"customMeshAngle"_q).toDouble(145.0);
	s.customMeshStops.clear();
	for (const auto &v : obj.value(u"customMeshStops"_q).toArray()) {
		if (const auto parsed = ParseHexRgb24(v.toString())) {
			s.customMeshStops.push_back(*parsed);
		}
	}

	s.customThemes.clear();
	for (const auto &v : obj.value(u"customThemes"_q).toArray()) {
		const auto to = v.toObject();
		CustomAestheticThemeEntry t;
		t.id = to.value(u"id"_q).toString().trimmed();
		t.title = to.value(u"title"_q).toString().trimmed();
		for (const auto &sv : to.value(u"stops"_q).toArray()) {
			if (const auto parsed = ParseHexRgb24(sv.toString())) {
				t.outgoingStops.push_back(*parsed);
			}
		}
		t.angleDegrees = to.value(u"angle"_q).toDouble(135.0);
		t.accentRgb = ParseHexRgb24(to.value(u"accent"_q).toString()).value_or(0x4C8DFFu);
		t.incomingDarkRgb = ParseHexRgb24(to.value(u"inDark"_q).toString()).value_or(0x171922u);
		t.incomingLightRgb = ParseHexRgb24(to.value(u"inLight"_q).toString()).value_or(0xF4F6FBu);
		t.glassAlpha = std::clamp(to.value(u"glassAlpha"_q).toDouble(0.56), 0.24, 0.88);
		t.sheenStrength = std::clamp(to.value(u"sheen"_q).toDouble(0.024), 0.0, 0.08);
		if (!t.id.isEmpty() && t.outgoingStops.size() >= 2) {
			s.customThemes.push_back(std::move(t));
		}
	}

	s.personalProfileColorEnabled = obj.value(u"personalProfileColorEnabled"_q).toBool(false);
	s.personalProfileColorScope = obj.value(u"personalProfileColorScope"_q).toString(u"all"_q);
	s.personalProfileTopRgb = ParseHexRgb24(obj.value(u"personalProfileTop"_q).toString()).value_or(0x2979FFu);
	s.personalProfileBottomRgb = ParseHexRgb24(obj.value(u"personalProfileBottom"_q).toString()).value_or(0x5E35B1u);

	s.topLockedByAccount.clear();
	const auto locksObj = obj.value(u"topLockedByAccount"_q).toObject();
	for (auto it = locksObj.begin(); it != locksObj.end(); ++it) {
		bool okAcc = false;
		const int64 accId = it.key().toLongLong(&okAcc);
		if (!okAcc) continue;
		std::vector<int64> ids;
		std::set<int64> seen;
		for (const auto &iv : it.value().toArray()) {
			const int64 did = iv.toVariant().toLongLong();
			if (did != 0 && seen.insert(did).second) {
				ids.push_back(did);
			}
		}
		if (!ids.empty()) {
			s.topLockedByAccount[accId] = std::move(ids);
		}
	}

	s.peerDiscord.clear();
	const auto pdObj = obj.value(u"peerDiscord"_q).toObject();
	for (auto it = pdObj.begin(); it != pdObj.end(); ++it) {
		bool okDid = false;
		const int64 did = it.key().toLongLong(&okDid);
		if (!okDid || did == 0) continue;
		const auto eo = it.value().toObject();
		PeerDiscordExtras ex;
		ex.effectId = eo.value(u"effectId"_q).toString(u"none"_q);
		ex.frameId = eo.value(u"frameId"_q).toString(u"none"_q);
		ex.duoUsername = eo.value(u"duoUsername"_q).toString().trimmed();
		ex.duoLabel = eo.value(u"duoLabel"_q).toString().trimmed();
		ex.secondPhone = eo.value(u"secondPhone"_q).toString().trimmed();
		s.peerDiscord[did] = std::move(ex);
	}

	s.hideCryptoProfileActions = obj.value(u"hideCryptoProfileActions"_q).toBool(false);
	s.collapseNftGiftsMenu = obj.value(u"collapseNftGiftsMenu"_q).toBool(false);
	s.hidePromptInjectionContext = obj.value(u"hidePromptInjectionContext"_q).toBool(false);
}

void SaveState() {
	EnsureStateLoaded();
	auto &s = State();
	++s.revision;

	QJsonObject obj;
	obj.insert(u"activeBubbleStyleId"_q, s.activeBubbleStyleId);
	obj.insert(u"bubbleMode"_q, s.bubbleMode);
	obj.insert(u"activeMeshPresetId"_q, s.activeMeshPresetId);
	obj.insert(u"customMeshAngle"_q, s.customMeshAngle);

	QJsonArray meshStopsArr;
	for (const uint32 rgb : s.customMeshStops) {
		meshStopsArr.append(FormatHexRgb24(rgb));
	}
	obj.insert(u"customMeshStops"_q, meshStopsArr);

	QJsonArray themesArr;
	for (const auto &t : s.customThemes) {
		QJsonObject to;
		to.insert(u"id"_q, t.id);
		to.insert(u"title"_q, t.title);
		QJsonArray stops;
		for (const uint32 rgb : t.outgoingStops) {
			stops.append(FormatHexRgb24(rgb));
		}
		to.insert(u"stops"_q, stops);
		to.insert(u"angle"_q, t.angleDegrees);
		to.insert(u"accent"_q, FormatHexRgb24(t.accentRgb));
		to.insert(u"inDark"_q, FormatHexRgb24(t.incomingDarkRgb));
		to.insert(u"inLight"_q, FormatHexRgb24(t.incomingLightRgb));
		to.insert(u"glassAlpha"_q, t.glassAlpha);
		to.insert(u"sheen"_q, t.sheenStrength);
		themesArr.append(to);
	}
	obj.insert(u"customThemes"_q, themesArr);

	obj.insert(u"personalProfileColorEnabled"_q, s.personalProfileColorEnabled);
	obj.insert(u"personalProfileColorScope"_q, s.personalProfileColorScope);
	obj.insert(u"personalProfileTop"_q, FormatHexRgb24(s.personalProfileTopRgb));
	obj.insert(u"personalProfileBottom"_q, FormatHexRgb24(s.personalProfileBottomRgb));

	QJsonObject locksObj;
	for (const auto &[accId, ids] : s.topLockedByAccount) {
		if (ids.empty()) continue;
		QJsonArray arr;
		for (const int64 did : ids) {
			arr.append(qint64(did));
		}
		locksObj.insert(QString::number(accId), arr);
	}
	obj.insert(u"topLockedByAccount"_q, locksObj);

	QJsonObject pdObj;
	for (const auto &[did, ex] : s.peerDiscord) {
		if ((ex.effectId.isEmpty() || ex.effectId == u"none"_q)
			&& (ex.frameId.isEmpty() || ex.frameId == u"none"_q)
			&& ex.duoUsername.isEmpty()
			&& ex.duoLabel.isEmpty()
			&& ex.secondPhone.isEmpty()) {
			continue;
		}
		QJsonObject eo;
		eo.insert(u"effectId"_q, ex.effectId);
		eo.insert(u"frameId"_q, ex.frameId);
		eo.insert(u"duoUsername"_q, ex.duoUsername);
		eo.insert(u"duoLabel"_q, ex.duoLabel);
		eo.insert(u"secondPhone"_q, ex.secondPhone);
		pdObj.insert(QString::number(did), eo);
	}
	obj.insert(u"peerDiscord"_q, pdObj);

	obj.insert(u"hideCryptoProfileActions"_q, s.hideCryptoProfileActions);
	obj.insert(u"collapseNftGiftsMenu"_q, s.collapseNftGiftsMenu);
	obj.insert(u"hidePromptInjectionContext"_q, s.hidePromptInjectionContext);

	WriteJsonFileAtomic(PastParityConfigPath(), obj);
}

// `mt-theme://` compatibility with MediaTok-iOS (`MTCustomAestheticTheme` JSON schema)
[[nodiscard]] QString ExportCustomThemeCode(const CustomAestheticThemeEntry &t) {
	QJsonObject obj;
	obj.insert(u"id"_q, t.id);
	obj.insert(u"title"_q, t.title);
	QJsonArray stops;
	for (const uint32 rgb : t.outgoingStops) {
		stops.append(qint64(rgb & 0xFFFFFFu));
	}
	obj.insert(u"outgoingStopsRGB"_q, stops);
	obj.insert(u"angleDegrees"_q, t.angleDegrees);
	obj.insert(u"accentRGB"_q, qint64(t.accentRgb & 0xFFFFFFu));
	obj.insert(u"incomingDarkRGB"_q, qint64(t.incomingDarkRgb & 0xFFFFFFu));
	obj.insert(u"incomingLightRGB"_q, qint64(t.incomingLightRgb & 0xFFFFFFu));
	obj.insert(u"outgoingTextRGB"_q, qint64(0xFFFFFF));
	obj.insert(u"glassAlpha"_q, t.glassAlpha);
	obj.insert(u"sheenStrength"_q, t.sheenStrength);

	const QByteArray raw = QJsonDocument(obj).toJson(QJsonDocument::Compact);
	QString b64 = QString::fromLatin1(raw.toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
	return u"mt-theme://"_q + b64;
}

[[nodiscard]] std::optional<CustomAestheticThemeEntry> ImportCustomThemeCode(const QString &code) {
	const auto trimmed = code.trimmed();
	if (!trimmed.startsWith(u"mt-theme://"_q, Qt::CaseInsensitive)) {
		return std::nullopt;
	}
	QByteArray b64 = trimmed.mid(11).toLatin1();
	b64.replace('-', '+').replace('_', '/');
	while ((b64.size() % 4) != 0) {
		b64.append('=');
	}
	const QByteArray jsonBytes = QByteArray::fromBase64(b64);
	const auto doc = QJsonDocument::fromJson(jsonBytes);
	if (!doc.isObject()) {
		return std::nullopt;
	}
	const auto o = doc.object();
	CustomAestheticThemeEntry t;
	t.id = u"custom_"_q + QUuid::createUuid().toString(QUuid::Id128).left(8).toLower();
	t.title = o.value(u"title"_q).toString().trimmed();
	if (t.title.isEmpty()) {
		t.title = u"Импортированная тема"_q;
	}
	for (const auto &v : o.value(u"outgoingStopsRGB"_q).toArray()) {
		if (v.isString()) {
			if (const auto p = ParseHexRgb24(v.toString())) t.outgoingStops.push_back(*p);
		} else {
			t.outgoingStops.push_back(uint32(v.toVariant().toULongLong()) & 0xFFFFFFu);
		}
	}
	if (t.outgoingStops.size() < 2) {
		return std::nullopt;
	}
	if (t.outgoingStops.size() > 4) {
		t.outgoingStops.resize(4);
	}
	t.angleDegrees = std::fmod(o.value(u"angleDegrees"_q).toDouble(135.0), 360.0);
	if (t.angleDegrees < 0.0) t.angleDegrees += 360.0;
	t.accentRgb = uint32(o.value(u"accentRGB"_q).toVariant().toULongLong()) & 0xFFFFFFu;
	if (t.accentRgb == 0) t.accentRgb = t.outgoingStops.front();
	t.incomingDarkRgb = uint32(o.value(u"incomingDarkRGB"_q).toVariant().toULongLong()) & 0xFFFFFFu;
	if (t.incomingDarkRgb == 0) t.incomingDarkRgb = 0x171922u;
	t.incomingLightRgb = uint32(o.value(u"incomingLightRGB"_q).toVariant().toULongLong()) & 0xFFFFFFu;
	if (t.incomingLightRgb == 0) t.incomingLightRgb = 0xF4F6FBu;
	t.glassAlpha = std::clamp(o.value(u"glassAlpha"_q).toDouble(0.56), 0.24, 0.88);
	t.sheenStrength = std::clamp(o.value(u"sheenStrength"_q).toDouble(0.024), 0.0, 0.08);
	return t;
}

struct ResolvedBubbleSpec {
	QString id;
	QString shortLabel;
	std::vector<uint32> outgoingStops;
	uint32 incomingDarkRgb = 0x171922u;
	uint32 incomingLightRgb = 0xF4F6FBu;
	double angleDegrees = 135.0;
	double glassAlpha = 0.56;
	double sheenStrength = 0.024;
};

[[nodiscard]] std::optional<ResolvedBubbleSpec> ResolveActiveBubbleSpec() {
	EnsureStateLoaded();
	const auto &s = State();
	if (s.activeBubbleStyleId.isEmpty() || s.activeBubbleStyleId == u"off"_q) {
		return std::nullopt;
	}
	for (const auto &ct : s.customThemes) {
		if (ct.id == s.activeBubbleStyleId) {
			return ResolvedBubbleSpec{
				ct.id,
				ct.title,
				ct.outgoingStops,
				ct.incomingDarkRgb,
				ct.incomingLightRgb,
				ct.angleDegrees,
				ct.glassAlpha,
				ct.sheenStrength,
			};
		}
	}
	for (const auto &bs : BuiltinStylesCatalog()) {
		if (QLatin1String(bs.id) == s.activeBubbleStyleId) {
			if (bs.outgoingStops.empty()) {
				return std::nullopt;
			}
			return ResolvedBubbleSpec{
				QString::fromLatin1(bs.id),
				QString::fromUtf8(bs.shortLabel),
				bs.outgoingStops,
				bs.incomingDarkRgb,
				bs.incomingLightRgb,
				bs.angleDegrees,
				bs.glassAlpha,
				bs.sheenStrength,
			};
		}
	}
	return std::nullopt;
}

[[nodiscard]] QColor ComputeMidpointColor(const std::vector<uint32> &stops) {
	if (stops.empty()) {
		return QColor(41, 121, 255);
	}
	std::vector<OklchColor> lch;
	lch.reserve(stops.size());
	for (const uint32 c : stops) {
		lch.push_back(RgbToOklch(c));
	}
	const QRgb px = OklchToPremulArgb32(InterpolateOklch(lch, 0.5), 1.0);
	return QColor(qRed(px), qGreen(px), qBlue(px));
}

} // namespace

// ============================================================================
// 1. Public Chat Aesthetics API
// ============================================================================

bool IsBubbleAestheticsActive() {
	return ResolveActiveBubbleSpec().has_value();
}

QString ActiveBubbleAestheticsSummary() {
	if (const auto spec = ResolveActiveBubbleSpec()) {
		const bool isGlass = (State().bubbleMode == u"glass"_q);
		return isGlass
			? (spec->shortLabel + u" (Стекло)"_q)
			: spec->shortLabel;
	}
	return u"Стандарт"_q;
}

const Ui::BubblePattern *ActiveAestheticBubblePattern(
		QSize viewportSize,
		bool outbg,
		bool isDarkTheme,
		std::optional<QColor> *outAverage) {
	const auto spec = ResolveActiveBubbleSpec();
	if (!spec || viewportSize.width() <= 0 || viewportSize.height() <= 0) {
		return nullptr;
	}
	const bool isGlass = (State().bubbleMode == u"glass"_q);
	if (!outbg && !isGlass) {
		return nullptr;
	}

	auto &slot = outbg ? OutgoingPatternSlot() : IncomingPatternSlot();
	const QString key = u"%1#%2#%3#%4#%5"_q
		.arg(spec->id)
		.arg(State().revision)
		.arg(isGlass ? u"glass"_q : u"grad"_q)
		.arg(outbg ? u"out"_q : u"in"_q)
		.arg(isDarkTheme ? u"d"_q : u"l"_q);

	const int dpr = std::max(1, style::DevicePixelRatio());
	const QSize clampedLogical(
		std::clamp(viewportSize.width(), 64, 3840),
		std::clamp(viewportSize.height(), 64, 2400));

	if (slot.key != key || slot.baseTexture.isNull()) {
		slot.key = key;
		if (outbg) {
			const double alpha = isGlass ? spec->glassAlpha : 1.0;
			const double sheen = isGlass
				? std::min(0.08, spec->sheenStrength * 1.25)
				: spec->sheenStrength;
			slot.baseTexture = RenderOklchBubbleGradientImage(
				spec->outgoingStops,
				spec->angleDegrees,
				alpha,
				sheen,
				192,
				192);
			slot.averageColor = ComputeMidpointColor(spec->outgoingStops);
		} else {
			const uint32 inRgb = isDarkTheme ? spec->incomingDarkRgb : spec->incomingLightRgb;
			slot.baseTexture = RenderOklchBubbleGradientImage(
				{ inRgb, inRgb },
				135.0,
				0.68,
				0.018,
				96,
				96);
			slot.averageColor = Rgb24ToQColor(inRgb);
		}
		slot.viewportSize = QSize();
	}

	if (!slot.pattern) {
		slot.pattern = Ui::PrepareBubblePattern(style::main_palette::get().get());
		Ui::FinishBubblePatternOnMain(slot.pattern.get());
	}

	if (slot.viewportSize != clampedLogical || slot.pattern->pixmap.isNull()) {
		slot.viewportSize = clampedLogical;
		QImage scaled = slot.baseTexture.scaled(
			clampedLogical * dpr,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
		scaled.setDevicePixelRatio(dpr);
		slot.pattern->pixmap = QPixmap::fromImage(std::move(scaled));
	}

	if (outAverage) {
		*outAverage = slot.averageColor;
	}
	return slot.pattern.get();
}

bool HasMeshGradientWallpaper() {
	EnsureStateLoaded();
	const auto &s = State();
	if (s.activeMeshPresetId == u"custom"_q) {
		return s.customMeshStops.size() >= 2;
	}
	return !s.activeMeshPresetId.isEmpty() && s.activeMeshPresetId != u"off"_q;
}

QString MeshGradientWallpaperSummary() {
	EnsureStateLoaded();
	const auto &s = State();
	if (s.activeMeshPresetId == u"custom"_q && s.customMeshStops.size() >= 2) {
		return u"Свой OKLCH Mesh (%1 цв.)"_q.arg(s.customMeshStops.size());
	}
	for (const auto &p : MeshWallpaperPresets()) {
		if (QLatin1String(p.id) == s.activeMeshPresetId && p.stops.size() >= 2) {
			return QString::fromUtf8(p.title);
		}
	}
	return u"Выкл."_q;
}

QImage MeshGradientWallpaperForSize(QSize targetSize) {
	if (targetSize.width() <= 0 || targetSize.height() <= 0 || !HasMeshGradientWallpaper()) {
		return {};
	}
	EnsureStateLoaded();
	const auto &s = State();
	std::vector<uint32> stops;
	double angle = 145.0;
	if (s.activeMeshPresetId == u"custom"_q) {
		stops = s.customMeshStops;
		angle = s.customMeshAngle;
	} else {
		for (const auto &p : MeshWallpaperPresets()) {
			if (QLatin1String(p.id) == s.activeMeshPresetId) {
				stops = p.stops;
				angle = p.angle;
				break;
			}
		}
	}
	if (stops.size() < 2) {
		return {};
	}
	const QString key = u"%1#%2"_q.arg(s.activeMeshPresetId).arg(s.revision);
	auto &cache = MeshCache();
	if (cache.key != key || cache.baseMesh.isNull()) {
		cache.key = key;
		cache.baseMesh = RenderOklchMeshWallpaperImage(stops, angle, 320, 560);
		cache.scaled = QImage();
		cache.scaledSize = QSize();
	}
	const int dpr = std::max(1, style::DevicePixelRatio());
	const QSize phys(
		std::clamp(targetSize.width() * dpr, 32, 7680),
		std::clamp(targetSize.height() * dpr, 32, 4320));
	if (cache.scaledSize != phys || cache.scaled.isNull()) {
		cache.scaledSize = phys;
		cache.scaled = cache.baseMesh.scaled(
			phys,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
		cache.scaled.setDevicePixelRatio(dpr);
	}
	return cache.scaled;
}

bool HasPersonalProfileHeaderColors(bool isMyProfile) {
	EnsureStateLoaded();
	const auto &s = State();
	if (!s.personalProfileColorEnabled) {
		return false;
	}
	if (s.personalProfileColorScope == u"my"_q && !isMyProfile) {
		return false;
	}
	return true;
}

std::pair<QColor, QColor> PersonalProfileHeaderColors(bool isMyProfile) {
	EnsureStateLoaded();
	const auto &s = State();
	if (!HasPersonalProfileHeaderColors(isMyProfile)) {
		return { QColor(41, 121, 255), QColor(94, 53, 177) };
	}
	return { Rgb24ToQColor(s.personalProfileTopRgb), Rgb24ToQColor(s.personalProfileBottomRgb) };
}

QColor ReadableTextColorOver(const QColor &top, const QColor &bottom) {
	const double luma = 0.55 * PerceptualLuminance(QColorToRgb24(top))
		+ 0.45 * PerceptualLuminance(QColorToRgb24(bottom));
	return (luma > 0.42) ? QColor(18, 19, 23) : QColor(255, 255, 255);
}

void ShowPersonalProfileColorsBox(not_null<Window::SessionController*> controller) {
	EnsureStateLoaded();
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Персональный градиент шапки профиля"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		const auto enabledCheck = box->addRow(object_ptr<Ui::Checkbox>(
			container,
			u"Включить свой OKLCH-градиент шапки профиля (с авто-защитой контраста текста)"_q,
			State().personalProfileColorEnabled,
			st::defaultCheckbox));

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Где применять цвет шапки"_q));
		const int initScope = (State().personalProfileColorScope == u"my"_q) ? 0 : 1;
		const auto scopeGroup = std::make_shared<Ui::RadiobuttonGroup>(initScope);
		box->addRow(object_ptr<Ui::Radiobutton>(
			container,
			scopeGroup,
			0,
			u"Только в моём профиле"_q,
			st::autolockButton));
		box->addRow(object_ptr<Ui::Radiobutton>(
			container,
			scopeGroup,
			1,
			u"В моём и чужих профилях (если не задан 4K-баннер)"_q,
			st::autolockButton));

		const auto topRgbState = std::make_shared<uint32>(State().personalProfileTopRgb);
		const auto botRgbState = std::make_shared<uint32>(State().personalProfileBottomRgb);
		const auto labelVar = std::make_shared<rpl::variable<QString>>(
			u"Верхний цвет: %1  |  Нижний цвет: %2"_q.arg(
				FormatHexRgb24(*topRgbState),
				FormatHexRgb24(*botRgbState)));

		Ui::AddSkip(container);
		box->addRow(object_ptr<Ui::FlatLabel>(container, labelVar->value(), st::boxLabel));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать верхний цвет шапки в палитре..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (!weakBox) return;
			const QColor chosen = QColorDialog::getColor(
				Rgb24ToQColor(*topRgbState),
				weakBox.data(),
				u"Верхний цвет шапки профиля"_q);
			if (!chosen.isValid() || !weakBox) return;
			*topRgbState = QColorToRgb24(chosen);
			*labelVar = u"Верхний цвет: %1  |  Нижний цвет: %2"_q.arg(
				FormatHexRgb24(*topRgbState),
				FormatHexRgb24(*botRgbState));
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Выбрать нижний цвет шапки в палитре..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (!weakBox) return;
			const QColor chosen = QColorDialog::getColor(
				Rgb24ToQColor(*botRgbState),
				weakBox.data(),
				u"Нижний цвет шапки профиля"_q);
			if (!chosen.isValid() || !weakBox) return;
			*botRgbState = QColorToRgb24(chosen);
			*labelVar = u"Верхний цвет: %1  |  Нижний цвет: %2"_q.arg(
				FormatHexRgb24(*topRgbState),
				FormatHexRgb24(*botRgbState));
		});

		box->addButton(tr::lng_settings_save(), [=] {
			EnsureStateLoaded();
			State().personalProfileColorEnabled = enabledCheck->checked();
			State().personalProfileColorScope = (scopeGroup->current() == 0) ? u"my"_q : u"all"_q;
			State().personalProfileTopRgb = *topRgbState;
			State().personalProfileBottomRgb = *botRgbState;
			SaveState();
			RepaintAllWindowsNow();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Цвета шапки профиля сохранены"_q);
			}
			if (weakBox) weakBox->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { if (weakBox) weakBox->closeBox(); });
	}));
}

void ShowCustomThemeCreatorBox(
		not_null<Window::SessionController*> controller,
		const QString &editThemeId) {
	EnsureStateLoaded();
	const auto weakCtrl = base::make_weak(controller);
	CustomAestheticThemeEntry initial;
	initial.id = u"custom_"_q + QUuid::createUuid().toString(QUuid::Id128).left(8).toLower();
	initial.title = u"Моя тема OKLCH"_q;
	initial.outgoingStops = { 0x2979FFu, 0x7056F5u, 0xD85098u };
	initial.angleDegrees = 135.0;
	for (const auto &ct : State().customThemes) {
		if (ct.id == editThemeId) {
			initial = ct;
			break;
		}
	}

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Конструктор OKLCH-темы (mt-theme://)"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		const auto titleField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Название темы"_q),
			initial.title));

		QStringList hexList;
		for (const uint32 rgb : initial.outgoingStops) {
			hexList.push_back(FormatHexRgb24(rgb));
		}
		const auto stopsField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"2-4 цвета через запятую (например #2979FF, #7056F5, #D85098)"_q),
			hexList.join(u", "_q)));
		const QPointer<Ui::InputField> weakStopsField = stopsField;

		const auto angleField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Угол градиента 0..360 градусов (например 135)"_q),
			QString::number(int(std::round(initial.angleDegrees)))));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Добавить цвет из системной палитры..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (!weakBox || !weakStopsField) return;
			const QColor c = QColorDialog::getColor(QColor(41, 121, 255), weakBox.data(), u"Цвет градиента бабблов"_q);
			if (!c.isValid() || !weakStopsField) return;
			QString cur = weakStopsField->getLastText().trimmed();
			const QString hex = FormatHexRgb24(QColorToRgb24(c));
			QStringList parts = cur.split(',', Qt::SkipEmptyParts);
			if (parts.size() >= 4) {
				parts.removeFirst();
			}
			parts.append(hex);
			for (auto &p : parts) p = p.trimmed();
			weakStopsField->setText(parts.join(u", "_q));
		});

		Ui::AddSkip(container);
		Ui::AddDividerText(
			container,
			rpl::single(u"Код темы mt-theme:// полностью совместим между MediaTok-Windows и MediaTok-iOS."_q));

		box->addLeftButton(rpl::single(u"Импорт mt-theme://"_q), [=] {
			const QString clip = QGuiApplication::clipboard()->text().trimmed();
			const auto imported = ImportCustomThemeCode(clip);
			if (!imported) {
				if (const auto c = weakCtrl.get()) {
					c->showToast(u"Скопируйте ссылку mt-theme://... в буфер обмена и нажмите Импорт"_q);
				}
				return;
			}
			EnsureStateLoaded();
			State().customThemes.insert(State().customThemes.begin(), *imported);
			if (State().customThemes.size() > 16) {
				State().customThemes.resize(16);
			}
			State().activeBubbleStyleId = imported->id;
			ClearAestheticsRuntimeCaches();
			SaveState();
			RepaintAllWindowsNow();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Тема «%1» импортирована и активирована"_q.arg(imported->title));
			}
			if (weakBox) weakBox->closeBox();
		});

		box->addButton(rpl::single(u"Сохранить и копировать mt-theme://"_q), [=] {
			std::vector<uint32> parsedStops;
			for (const auto &tok : stopsField->getLastText().split(',', Qt::SkipEmptyParts)) {
				if (const auto p = ParseHexRgb24(tok)) {
					parsedStops.push_back(*p);
				}
			}
			if (parsedStops.size() < 2) {
				if (const auto c = weakCtrl.get()) {
					c->showToast(u"Укажите минимум 2 корректных #HEX цвета"_q);
				}
				return;
			}
			if (parsedStops.size() > 4) {
				parsedStops.resize(4);
			}
			bool okAngle = false;
			double angle = angleField->getLastText().trimmed().toDouble(&okAngle);
			if (!okAngle || !std::isfinite(angle)) angle = 135.0;
			angle = std::fmod(angle, 360.0);
			if (angle < 0.0) angle += 360.0;

			CustomAestheticThemeEntry entry = initial;
			entry.title = titleField->getLastText().trimmed().isEmpty()
				? u"Моя тема OKLCH"_q
				: titleField->getLastText().trimmed();
			entry.outgoingStops = std::move(parsedStops);
			entry.angleDegrees = angle;
			entry.accentRgb = entry.outgoingStops.front();

			EnsureStateLoaded();
			auto &list = State().customThemes;
			auto it = std::find_if(list.begin(), list.end(), [&](const auto &x) { return x.id == entry.id; });
			if (it != list.end()) {
				*it = entry;
			} else {
				list.insert(list.begin(), entry);
				if (list.size() > 16) list.resize(16);
			}
			State().activeBubbleStyleId = entry.id;
			ClearAestheticsRuntimeCaches();
			SaveState();
			RepaintAllWindowsNow();

			const QString shareCode = ExportCustomThemeCode(entry);
			QGuiApplication::clipboard()->setText(shareCode);
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Тема «%1» применена; код mt-theme:// скопирован"_q.arg(entry.title));
			}
			if (weakBox) weakBox->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { if (weakBox) weakBox->closeBox(); });
	}));
}

void ShowChatAestheticsStudioBox(
		not_null<Window::SessionController*> controller,
		PeerData *peer) {
	EnsureStateLoaded();
	const auto weakCtrl = base::make_weak(controller);
	const auto peerId = peer ? peer->id : PeerId(0);
	const auto weakSession = peer ? base::make_weak(&peer->session()) : base::weak_ptr<Main::Session>();

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Chat Aesthetics Studio (Apple & Google OKLCH)"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		Ui::AddSubsectionTitle(container, rpl::single(u"Режим рендера бабблов сообщений"_q));
		const int initMode = (State().bubbleMode == u"glass"_q) ? 1 : 0;
		const auto modeGroup = std::make_shared<Ui::RadiobuttonGroup>(initMode);
		box->addRow(object_ptr<Ui::Radiobutton>(
			container,
			modeGroup,
			0,
			u"Перцептивный OKLCH-градиент (без серой дымки и бандинга)"_q,
			st::autolockButton));
		box->addRow(object_ptr<Ui::Radiobutton>(
			container,
			modeGroup,
			1,
			u"Полупрозрачное стекло (OKLCH Glass + блик преломления)"_q,
			st::autolockButton));
		modeGroup->setChangedCallback([=](int v) {
			EnsureStateLoaded();
			State().bubbleMode = (v == 1) ? u"glass"_q : u"gradient"_q;
			ClearAestheticsRuntimeCaches();
			SaveState();
			RepaintAllWindowsNow();
		});

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Коллекции бабблов Apple & Google"_q));

		std::vector<std::pair<QString, QString>> allStyleChoices;
		for (const auto &bs : BuiltinStylesCatalog()) {
			allStyleChoices.emplace_back(
				QString::fromLatin1(bs.id),
				u"%1 — %2"_q.arg(QString::fromUtf8(bs.title), QString::fromUtf8(bs.subtitle)));
		}
		for (const auto &ct : State().customThemes) {
			allStyleChoices.emplace_back(
				ct.id,
				u"%1 (Своя тема • %2 цв., %3 град.)"_q
					.arg(ct.title)
					.arg(ct.outgoingStops.size())
					.arg(int(std::round(ct.angleDegrees))));
		}

		int initStyleIdx = 0;
		for (int i = 0; i < int(allStyleChoices.size()); ++i) {
			if (allStyleChoices[i].first == State().activeBubbleStyleId) {
				initStyleIdx = i;
				break;
			}
		}
		const auto styleGroup = std::make_shared<Ui::RadiobuttonGroup>(initStyleIdx);
		for (int i = 0; i < int(allStyleChoices.size()); ++i) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				styleGroup,
				i,
				allStyleChoices[i].second,
				st::autolockButton));
		}
		styleGroup->setChangedCallback([=](int idx) {
			if (idx < 0 || idx >= int(allStyleChoices.size())) return;
			EnsureStateLoaded();
			State().activeBubbleStyleId = allStyleChoices[idx].first;
			ClearAestheticsRuntimeCaches();
			SaveState();
			RepaintAllWindowsNow();
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Создать свою OKLCH-тему или импортировать mt-theme://..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				const QString editId = State().activeBubbleStyleId.startsWith(u"custom_"_q)
					? State().activeBubbleStyleId
					: QString();
				ShowCustomThemeCreatorBox(c, editId);
			}
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"2D OKLCH Mesh градиентные обои чатов (Bayer 4x4)"_q));

		const auto &meshPresets = MeshWallpaperPresets();
		int initMeshIdx = 0;
		for (int i = 0; i < int(meshPresets.size()); ++i) {
			if (QLatin1String(meshPresets[i].id) == State().activeMeshPresetId) {
				initMeshIdx = i;
				break;
			}
		}
		const auto meshGroup = std::make_shared<Ui::RadiobuttonGroup>(initMeshIdx);
		for (int i = 0; i < int(meshPresets.size()); ++i) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				meshGroup,
				i,
				QString::fromUtf8(meshPresets[i].title),
				st::autolockButton));
		}
		meshGroup->setChangedCallback([=](int idx) {
			if (idx < 0 || idx >= int(meshPresets.size())) return;
			EnsureStateLoaded();
			State().activeMeshPresetId = QString::fromLatin1(meshPresets[idx].id);
			ClearAestheticsRuntimeCaches();
			SaveState();
			RepaintAllWindowsNow();
		});

		Ui::AddSkip(container);
		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Несжатые 4K фото-обои (глобальные и на отдельный чат)..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			const auto c = weakCtrl.get();
			if (!c) return;
			PeerData *p = nullptr;
			if (const auto s = weakSession.get(); s && peerId) {
				p = s->data().peerLoaded(peerId);
			}
			ShowWallpaper4kStudioBox(c, p);
		});

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Персональный цвет шапки профиля (с защитой контраста)..."_q),
			st::infoProfileButton))->setClickedCallback([=] {
			if (weakBox) weakBox->closeBox();
			if (const auto c = weakCtrl.get()) {
				ShowPersonalProfileColorsBox(c);
			}
		});

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

// ============================================================================
// 2. Top-Lock Pinned Chats ("Зафиксировать сверху")
// ============================================================================

bool IsDialogTopLocked(int64 accountUserId, int64 dialogId) {
	if (accountUserId == 0 || dialogId == 0) {
		return false;
	}
	EnsureStateLoaded();
	const auto it = State().topLockedByAccount.find(accountUserId);
	if (it == State().topLockedByAccount.end()) {
		return false;
	}
	return std::find(it->second.begin(), it->second.end(), dialogId) != it->second.end();
}

std::vector<int64> OrderedTopLockedDialogs(int64 accountUserId) {
	EnsureStateLoaded();
	const auto it = State().topLockedByAccount.find(accountUserId);
	return (it != State().topLockedByAccount.end()) ? it->second : std::vector<int64>{};
}

bool ToggleDialogTopLocked(int64 accountUserId, int64 dialogId) {
	if (accountUserId == 0 || dialogId == 0) {
		return false;
	}
	EnsureStateLoaded();
	auto &vec = State().topLockedByAccount[accountUserId];
	const auto it = std::find(vec.begin(), vec.end(), dialogId);
	bool nowLocked = false;
	if (it != vec.end()) {
		vec.erase(it);
		nowLocked = false;
	} else {
		vec.insert(vec.begin(), dialogId);
		nowLocked = true;
	}
	SaveState();
	return nowLocked;
}

void EnforceTopLockedOrder(
		int64 accountUserId,
		std::vector<Dialogs::Key> &data,
		int32 filterId,
		bool isUserReorder) {
	if (filterId != 0 || accountUserId == 0 || data.size() <= 1) {
		return;
	}
	EnsureStateLoaded();
	auto it = State().topLockedByAccount.find(accountUserId);
	if (it == State().topLockedByAccount.end() || it->second.empty()) {
		return;
	}
	const auto &lockedOrder = it->second;
	std::set<int64> lockedSet(lockedOrder.begin(), lockedOrder.end());

	auto keyDialogId = [](const Dialogs::Key &k) -> int64 {
		if (const auto h = k.history()) {
			return int64(getDialogIdFromPeer(h->peer));
		}
		return 0;
	};

	if (isUserReorder) {
		std::vector<Dialogs::Key> lockedKeys;
		std::vector<Dialogs::Key> normalKeys;
		std::vector<int64> newLockedOrder;
		for (const auto &k : data) {
			const int64 did = keyDialogId(k);
			if (did != 0 && lockedSet.count(did)) {
				lockedKeys.push_back(k);
				newLockedOrder.push_back(did);
			} else {
				normalKeys.push_back(k);
			}
		}
		if (lockedKeys.empty()) {
			return;
		}
		for (const int64 oldDid : lockedOrder) {
			if (std::find(newLockedOrder.begin(), newLockedOrder.end(), oldDid) == newLockedOrder.end()) {
				newLockedOrder.push_back(oldDid);
			}
		}
		if (newLockedOrder != it->second) {
			it->second = std::move(newLockedOrder);
			SaveState();
		}
		lockedKeys.insert(lockedKeys.end(), normalKeys.begin(), normalKeys.end());
		data = std::move(lockedKeys);
	} else {
		std::map<int64, Dialogs::Key> presentLocked;
		std::vector<Dialogs::Key> normalKeys;
		for (const auto &k : data) {
			const int64 did = keyDialogId(k);
			if (did != 0 && lockedSet.count(did)) {
				presentLocked.emplace(did, k);
			} else {
				normalKeys.push_back(k);
			}
		}
		if (presentLocked.empty()) {
			return;
		}
		std::vector<Dialogs::Key> merged;
		merged.reserve(data.size());
		for (const int64 did : lockedOrder) {
			const auto pit = presentLocked.find(did);
			if (pit != presentLocked.end()) {
				merged.push_back(pit->second);
			}
		}
		merged.insert(merged.end(), normalKeys.begin(), normalKeys.end());
		data = std::move(merged);
	}

	for (int i = 0; i < int(data.size()); ++i) {
		data[i].entry()->cachePinnedIndex(filterId, i + 1);
	}
}

void ShowTopLockedChatsManagerBox(not_null<Window::SessionController*> controller) {
	EnsureStateLoaded();
	const auto weakCtrl = base::make_weak(controller);
	const int64 accId = int64(controller->session().userId().bare);

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Верхние закрепы без смещения"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		box->addRow(object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(u"Зафиксированные сверху чаты всегда удерживаются над обычными закрепами и не сдвигаются вниз при добавлении новых закрепов или синхронизации с сервером. Зафиксировать любой закреплённый чат можно через ПКМ по чату в списке -> «Зафиксировать закреп сверху»."_q),
			st::boxLabel));

		const auto ids = OrderedTopLockedDialogs(accId);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(
			container,
			rpl::single(u"Зафиксированные чаты (%1)"_q.arg(ids.size())));

		if (ids.empty()) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				container,
				rpl::single(u"Список пуст. Нажмите правой кнопкой мыши по чату в списке диалогов и выберите «Зафиксировать закреп сверху»."_q),
				st::boxDividerLabel));
		} else {
			for (const int64 did : ids) {
				QString title = u"Чат #%1"_q.arg(did);
				if (const auto c = weakCtrl.get()) {
					for (const auto &row : c->session().data().pinnedChatsOrder((Data::Folder*)nullptr)) {
						if (const auto h = row.history()) {
							if (int64(getDialogIdFromPeer(h->peer)) == did) {
								title = h->peer->name();
								break;
							}
						}
					}
				}
				container->add(object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(u"Снять фиксацию: %1"_q.arg(title)),
					st::infoBlockButton))->setClickedCallback([=] {
					const auto c = weakCtrl.get();
					if (!c) return;
					(void)ToggleDialogTopLocked(accId, did);
					c->session().data().notifyPinnedDialogsOrderUpdated();
					c->showToast(u"Фиксация сверху снята: %1"_q.arg(title));
					if (weakBox) weakBox->closeBox();
				});
			}
		}

		box->addButton(rpl::single(u"Готово"_q), [=] {
			if (weakBox) weakBox->closeBox();
		});
	}));
}

// ============================================================================
// 3. Discord Profile Banner Effects (10 FX), Avatar Frames (8 Frames), Duo & 2nd Phone
// ============================================================================

namespace {

struct NamedOption {
	const char *id;
	const char *title;
};

constexpr std::array<NamedOption, 11> kBannerEffects = {{
	{ "none", "Выкл." },
	{ "aurora", "Северное сияние (Aurora)" },
	{ "fireflies", "Светлячки (Fireflies)" },
	{ "lightning", "Молнии (Lightning)" },
	{ "sakura", "Лепестки сакуры (Sakura)" },
	{ "fire", "Искры пламени (Fire)" },
	{ "matrix", "Матрица (Matrix)" },
	{ "neon", "Неоновая сетка (Neon)" },
	{ "snow", "Снегопад (Snow)" },
	{ "rain", "Ночной дождь (Rain)" },
	{ "stars", "Звёздное небо (Stars)" },
}};

constexpr std::array<NamedOption, 9> kAvatarFrames = {{
	{ "none", "Без рамки" },
	{ "neon_cyan", "Неоновый циан (Neon Cyan)" },
	{ "rainbow", "Хроматическое кольцо (Rainbow)" },
	{ "fire", "Огненная корона (Fire)" },
	{ "gold", "Золото 24K (Gold)" },
	{ "toxic", "Токсичный изумруд (Toxic)" },
	{ "sakura", "Розовая сакура (Sakura)" },
	{ "glitch", "Кибер-глитч (Glitch)" },
	{ "obsidian", "Титановый обсидиан (Obsidian)" },
}};

[[nodiscard]] PeerDiscordExtras LookupPeerDiscordExtras(not_null<const PeerData*> peer) {
	EnsureStateLoaded();
	const int64 did = VisualDialogId(peer);
	const auto it = State().peerDiscord.find(did);
	PeerDiscordExtras res = (it != State().peerDiscord.end()) ? it->second : PeerDiscordExtras{};

	// Fallback to remote Sync v2 cache if local override isn't set
	const auto remote = LoadMergedSyncProfilePayload(did);
	if (!remote.isEmpty()) {
		if (res.effectId == u"none"_q || res.effectId.isEmpty()) {
			const auto re = remote.value(u"effectId"_q).toString().trimmed();
			if (!re.isEmpty()) res.effectId = re;
		}
		if (res.frameId == u"none"_q || res.frameId.isEmpty()) {
			const auto rf = remote.value(u"avatarFrameId"_q).toString().trimmed();
			if (!rf.isEmpty()) res.frameId = rf;
		}
		if (res.duoUsername.isEmpty()) {
			res.duoUsername = remote.value(u"duoUsername"_q).toString().trimmed();
		}
		if (res.duoLabel.isEmpty()) {
			res.duoLabel = remote.value(u"duoLabel"_q).toString().trimmed();
		}
		if (res.secondPhone.isEmpty()) {
			const auto phones = remote.value(u"alsoPhones"_q).toArray();
			if (!phones.isEmpty()) {
				res.secondPhone = phones.first().toString().trimmed();
			}
		}
	}
	return res;
}

} // namespace

QString PeerBannerEffectId(not_null<const PeerData*> peer) {
	return LookupPeerDiscordExtras(peer).effectId;
}

void SetPeerBannerEffectId(int64 dialogId, const QString &effectId) {
	EnsureStateLoaded();
	State().peerDiscord[dialogId].effectId = effectId.trimmed().isEmpty() ? u"none"_q : effectId.trimmed();
	SaveState();
}

QString PeerAvatarFrameId(not_null<const PeerData*> peer) {
	return LookupPeerDiscordExtras(peer).frameId;
}

void SetPeerAvatarFrameId(int64 dialogId, const QString &frameId) {
	EnsureStateLoaded();
	State().peerDiscord[dialogId].frameId = frameId.trimmed().isEmpty() ? u"none"_q : frameId.trimmed();
	SaveState();
}

QString PeerDuoPartner(not_null<const PeerData*> peer) {
	return LookupPeerDiscordExtras(peer).duoUsername;
}

QString PeerDuoLabel(not_null<const PeerData*> peer) {
	return LookupPeerDiscordExtras(peer).duoLabel;
}

void SetPeerDuoBadge(int64 dialogId, const QString &username, const QString &label) {
	EnsureStateLoaded();
	auto &ex = State().peerDiscord[dialogId];
	ex.duoUsername = username.trimmed();
	if (ex.duoUsername.startsWith('@')) {
		ex.duoUsername = ex.duoUsername.mid(1).trimmed();
	}
	ex.duoLabel = label.trimmed();
	SaveState();
}

QString PeerSecondPhone(not_null<const PeerData*> peer) {
	return LookupPeerDiscordExtras(peer).secondPhone;
}

void SetPeerSecondPhone(int64 dialogId, const QString &secondPhone) {
	EnsureStateLoaded();
	State().peerDiscord[dialogId].secondPhone = secondPhone.trimmed();
	SaveState();
}

void PaintProfileBannerEffect(
		QPainter &p,
		const QRect &rect,
		const QString &effectId) {
	if (effectId.isEmpty() || effectId == u"none"_q || rect.isEmpty()) {
		return;
	}
	PainterHighQualityEnabler hq(p);
	p.save();
	p.setClipRect(rect);

	auto hash01 = [](uint32 seed) -> double {
		uint32 x = seed * 2654435761u;
		x ^= (x >> 16);
		x *= 2246822519u;
		x ^= (x >> 13);
		return double(x & 0xFFFFu) / 65535.0;
	};

	const double w = rect.width();
	const double h = rect.height();
	const double ox = rect.x();
	const double oy = rect.y();

	if (effectId == u"aurora"_q) {
		QLinearGradient g1(ox, oy, ox + w, oy + h * 0.85);
		g1.setColorAt(0.0, QColor(16, 185, 129, 72));
		g1.setColorAt(0.48, QColor(56, 189, 248, 66));
		g1.setColorAt(1.0, QColor(139, 92, 246, 74));
		p.fillRect(rect, g1);
		QPainterPath ribbon;
		ribbon.moveTo(ox, oy + h * 0.55);
		ribbon.cubicTo(ox + w * 0.28, oy + h * 0.18, ox + w * 0.68, oy + h * 0.82, ox + w, oy + h * 0.32);
		ribbon.lineTo(ox + w, oy);
		ribbon.lineTo(ox, oy);
		ribbon.closeSubpath();
		QLinearGradient rg(ox, oy, ox + w, oy + h * 0.5);
		rg.setColorAt(0.0, QColor(52, 211, 153, 55));
		rg.setColorAt(1.0, QColor(99, 102, 241, 45));
		p.fillPath(ribbon, rg);
	} else if (effectId == u"fireflies"_q || effectId == u"stars"_q || effectId == u"snow"_q) {
		const bool isFireflies = (effectId == u"fireflies"_q);
		const bool isSnow = (effectId == u"snow"_q);
		p.setPen(Qt::NoPen);
		const int count = isSnow ? 34 : 28;
		for (int i = 0; i < count; ++i) {
			const double px = ox + hash01(i * 3 + 1) * w;
			const double py = oy + hash01(i * 3 + 2) * h;
			const double r = (isSnow ? 2.0 : 1.6) + hash01(i * 3 + 3) * (isFireflies ? 4.2 : 2.8);
			QRadialGradient rg(QPointF(px, py), r * 2.2);
			const QColor core = isFireflies
				? QColor(250, 224, 92, 185)
				: isSnow
				? QColor(240, 249, 255, 195)
				: QColor(224, 231, 255, 190);
			QColor fade = core;
			fade.setAlpha(0);
			rg.setColorAt(0.0, core);
			rg.setColorAt(1.0, fade);
			p.setBrush(rg);
			p.drawEllipse(QPointF(px, py), r * 2.0, r * 2.0);
		}
	} else if (effectId == u"sakura"_q) {
		p.setPen(Qt::NoPen);
		for (int i = 0; i < 22; ++i) {
			const double px = ox + hash01(i * 5 + 11) * w;
			const double py = oy + hash01(i * 5 + 13) * h;
			const double rw = 4.5 + hash01(i * 5 + 17) * 5.0;
			const double angle = hash01(i * 5 + 19) * 180.0;
			p.save();
			p.translate(px, py);
			p.rotate(angle);
			p.setBrush(QColor(251, 164, 202, 155));
			p.drawEllipse(QPointF(0, 0), rw, rw * 0.52);
			p.restore();
		}
	} else if (effectId == u"fire"_q) {
		QLinearGradient fg(ox, oy + h, ox, oy + h * 0.25);
		fg.setColorAt(0.0, QColor(239, 68, 68, 105));
		fg.setColorAt(0.5, QColor(249, 115, 22, 55));
		fg.setColorAt(1.0, QColor(249, 115, 22, 0));
		p.fillRect(rect, fg);
		p.setPen(Qt::NoPen);
		for (int i = 0; i < 24; ++i) {
			const double px = ox + hash01(i * 7 + 3) * w;
			const double py = oy + h * (0.45 + 0.52 * hash01(i * 7 + 5));
			const double r = 1.5 + hash01(i * 7 + 9) * 2.6;
			p.setBrush(QColor(253, 186, 116, 175));
			p.drawEllipse(QPointF(px, py), r, r);
		}
	} else if (effectId == u"lightning"_q) {
		QPen boltPen(QColor(186, 230, 253, 185), 1.8);
		p.setPen(boltPen);
		for (int b = 0; b < 3; ++b) {
			double cx = ox + w * (0.20 + b * 0.30);
			double cy = oy;
			QPainterPath bolt(QPointF(cx, cy));
			for (int s = 1; s <= 5; ++s) {
				cx += (hash01(b * 31 + s * 7) - 0.5) * 34.0;
				cy = oy + (h * s) / 5.0;
				bolt.lineTo(cx, cy);
			}
			p.drawPath(bolt);
		}
	} else if (effectId == u"matrix"_q) {
		QPen colPen(QColor(34, 197, 94, 105), 1.4);
		p.setPen(colPen);
		const int cols = std::max(8, int(w / 18.0));
		for (int c = 0; c < cols; ++c) {
			const double x = ox + c * 18.0 + 6.0;
			const double y0 = oy + hash01(c * 13 + 1) * h * 0.45;
			const double len = 18.0 + hash01(c * 13 + 2) * h * 0.45;
			p.drawLine(QPointF(x, y0), QPointF(x, std::min(oy + h, y0 + len)));
		}
	} else if (effectId == u"neon"_q) {
		QLinearGradient ng(ox, oy, ox + w, oy + h);
		ng.setColorAt(0.0, QColor(6, 182, 212, 56));
		ng.setColorAt(1.0, QColor(217, 70, 239, 62));
		p.fillRect(rect, ng);
		p.setPen(QPen(QColor(56, 189, 248, 52), 1.0));
		for (double y = oy + 16.0; y < oy + h; y += 20.0) {
			p.drawLine(QPointF(ox, y), QPointF(ox + w, y));
		}
		for (double x = ox + 20.0; x < ox + w; x += 28.0) {
			p.drawLine(QPointF(x, oy), QPointF(x, oy + h));
		}
	} else if (effectId == u"rain"_q) {
		p.setPen(QPen(QColor(186, 230, 253, 105), 1.2));
		for (int i = 0; i < 36; ++i) {
			const double x = ox + hash01(i * 11 + 4) * w;
			const double y = oy + hash01(i * 11 + 8) * h;
			p.drawLine(QPointF(x, y), QPointF(x - 5.0, y + 14.0));
		}
	}

	p.restore();
}

void PaintProfileAvatarFrame(
		QPainter &p,
		const QRect &avatarRect,
		const QString &frameId) {
	if (frameId.isEmpty() || frameId == u"none"_q || avatarRect.width() < 16) {
		return;
	}
	PainterHighQualityEnabler hq(p);
	p.save();
	const QRectF r = QRectF(avatarRect).adjusted(-3.0, -3.0, 3.0, 3.0);
	const QPointF center = r.center();
	const double ringW = std::max(2.4, avatarRect.width() * 0.042);

	QBrush strokeBrush = QColor(56, 189, 248);
	if (frameId == u"neon_cyan"_q) {
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0.0, QColor(34, 211, 238));
		g.setColorAt(0.5, QColor(59, 130, 246));
		g.setColorAt(1.0, QColor(45, 212, 191));
		strokeBrush = g;
	} else if (frameId == u"rainbow"_q) {
		QConicalGradient cg(center, 45.0);
		cg.setColorAt(0.00, QColor(59, 130, 246));
		cg.setColorAt(0.20, QColor(168, 85, 247));
		cg.setColorAt(0.40, QColor(236, 72, 153));
		cg.setColorAt(0.60, QColor(245, 158, 11));
		cg.setColorAt(0.80, QColor(16, 185, 129));
		cg.setColorAt(1.00, QColor(59, 130, 246));
		strokeBrush = cg;
	} else if (frameId == u"fire"_q) {
		QLinearGradient g(r.bottomLeft(), r.topRight());
		g.setColorAt(0.0, QColor(220, 38, 38));
		g.setColorAt(0.55, QColor(249, 115, 22));
		g.setColorAt(1.0, QColor(253, 224, 71));
		strokeBrush = g;
	} else if (frameId == u"gold"_q) {
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0.0, QColor(254, 240, 138));
		g.setColorAt(0.5, QColor(234, 179, 8));
		g.setColorAt(1.0, QColor(161, 98, 7));
		strokeBrush = g;
	} else if (frameId == u"toxic"_q) {
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0.0, QColor(163, 230, 53));
		g.setColorAt(1.0, QColor(16, 185, 129));
		strokeBrush = g;
	} else if (frameId == u"sakura"_q) {
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0.0, QColor(251, 207, 232));
		g.setColorAt(0.5, QColor(244, 114, 182));
		g.setColorAt(1.0, QColor(192, 132, 252));
		strokeBrush = g;
	} else if (frameId == u"glitch"_q) {
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(QColor(244, 63, 94, 185), ringW * 0.75));
		p.drawEllipse(r.translated(-1.6, 0.0));
		p.setPen(QPen(QColor(34, 211, 238, 195), ringW * 0.75));
		p.drawEllipse(r.translated(1.6, 0.0));
		p.restore();
		return;
	} else if (frameId == u"obsidian"_q) {
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0.0, QColor(148, 163, 184));
		g.setColorAt(0.5, QColor(51, 65, 85));
		g.setColorAt(1.0, QColor(15, 23, 42));
		strokeBrush = g;
	}

	QPen outerGlow(strokeBrush, ringW * 2.1);
	p.setOpacity(0.28);
	p.setBrush(Qt::NoBrush);
	p.setPen(outerGlow);
	p.drawEllipse(r.adjusted(-1.2, -1.2, 1.2, 1.2));

	p.setOpacity(1.0);
	p.setPen(QPen(strokeBrush, ringW));
	p.drawEllipse(r);
	p.restore();
}

void ShowDiscordEffectsStudioBox(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer) {
	EnsureStateLoaded();
	const auto weakCtrl = base::make_weak(controller);
	const auto weakSession = base::make_weak(&peer->session());
	const auto peerId = peer->id;
	const int64 did = VisualDialogId(peer);
	const bool isSelf = peer->isSelf();
	const auto current = LookupPeerDiscordExtras(peer);

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Discord-эффекты шапки, рамка, Duo и 2-й номер"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		Ui::AddSubsectionTitle(container, rpl::single(u"Эффект поверх шапки профиля (10 эффектов)"_q));
		int initFx = 0;
		for (int i = 0; i < int(kBannerEffects.size()); ++i) {
			if (QLatin1String(kBannerEffects[i].id) == current.effectId) {
				initFx = i;
				break;
			}
		}
		const auto fxGroup = std::make_shared<Ui::RadiobuttonGroup>(initFx);
		for (int i = 0; i < int(kBannerEffects.size()); ++i) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				fxGroup,
				i,
				QString::fromUtf8(kBannerEffects[i].title),
				st::autolockButton));
		}

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Рамка вокруг аватара профиля (8 рамок)"_q));
		int initFrame = 0;
		for (int i = 0; i < int(kAvatarFrames.size()); ++i) {
			if (QLatin1String(kAvatarFrames[i].id) == current.frameId) {
				initFrame = i;
				break;
			}
		}
		const auto frameGroup = std::make_shared<Ui::RadiobuttonGroup>(initFrame);
		for (int i = 0; i < int(kAvatarFrames.size()); ++i) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				container,
				frameGroup,
				i,
				QString::fromUtf8(kAvatarFrames[i].title),
				st::autolockButton));
		}

		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Duo-профиль и второй номер телефона"_q));
		const auto duoUserField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Duo-партнёр (@username, пусто = выкл.)"_q),
			current.duoUsername));
		const auto duoLabelField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Подпись Duo (например Duo / Bestie / Partner)"_q),
			current.duoLabel));
		const auto secondPhoneField = box->addRow(object_ptr<Ui::InputField>(
			container,
			st::defaultInputField,
			rpl::single(u"Второй номер в профиле (например +888 0142 7777)"_q),
			current.secondPhone));

		box->addButton(tr::lng_settings_save(), [=] {
			const int fxIdx = std::clamp(fxGroup->current(), 0, int(kBannerEffects.size()) - 1);
			const int frIdx = std::clamp(frameGroup->current(), 0, int(kAvatarFrames.size()) - 1);
			const QString fxId = QString::fromLatin1(kBannerEffects[fxIdx].id);
			const QString frId = QString::fromLatin1(kAvatarFrames[frIdx].id);
			const QString duoU = duoUserField->getLastText().trimmed();
			const QString duoL = duoLabelField->getLastText().trimmed();
			const QString phone2 = secondPhoneField->getLastText().trimmed();

			SetPeerBannerEffectId(did, fxId);
			SetPeerAvatarFrameId(did, frId);
			SetPeerDuoBadge(did, duoU, duoL);
			SetPeerSecondPhone(did, phone2);

			if (isSelf) {
				QJsonObject delta;
				delta.insert(u"effectId"_q, fxId);
				delta.insert(u"avatarFrameId"_q, frId);
				delta.insert(u"duoUsername"_q, PeerDuoPartner(peer));
				delta.insert(u"duoLabel"_q, duoL);
				QJsonArray phonesArr;
				if (!phone2.isEmpty()) phonesArr.append(phone2);
				delta.insert(u"alsoPhones"_q, phonesArr);
				PublishMergedProfileToCloudAsync(did, delta, "MediaTok/DiscordParity-v2");
			}
			if (const auto s = weakSession.get()) {
				if (const auto loaded = s->data().peerLoaded(peerId)) {
					s->changes().peerUpdated(loaded, Data::PeerUpdate::Flag::FullInfo);
				}
			}
			RepaintAllWindowsNow();
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Эффекты шапки, рамка, Duo и 2-й номер сохранены"_q);
			}
			if (weakBox) weakBox->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { if (weakBox) weakBox->closeBox(); });
	}));
}

// ============================================================================
// 4. Per-Item Profile Menu Cleanup & RAM Cache Purger (b3874/b3877/b3878)
// ============================================================================

bool IsCryptoProfileActionsHidden() {
	EnsureStateLoaded();
	return State().hideCryptoProfileActions;
}

void SetCryptoProfileActionsHidden(bool hidden) {
	EnsureStateLoaded();
	State().hideCryptoProfileActions = hidden;
	SaveState();
}

bool IsCollapsedNftGiftsMenuEnabled() {
	EnsureStateLoaded();
	return State().collapseNftGiftsMenu;
}

void SetCollapsedNftGiftsMenuEnabled(bool enabled) {
	EnsureStateLoaded();
	State().collapseNftGiftsMenu = enabled;
	SaveState();
}

bool IsPromptInjectionContextHidden() {
	EnsureStateLoaded();
	return State().hidePromptInjectionContext;
}

void SetPromptInjectionContextHidden(bool hidden) {
	EnsureStateLoaded();
	State().hidePromptInjectionContext = hidden;
	SaveState();
}

void RegisterAestheticsCachePurger(Fn<void()> purger) {
	if (purger) {
		ExternalPurgers().push_back(std::move(purger));
	}
}

int64 PurgeMediaTokRamCaches() {
	int64 beforeBytes = 0;
#ifdef Q_OS_WIN
	PROCESS_MEMORY_COUNTERS pmcBefore{};
	if (GetProcessMemoryInfo(GetCurrentProcess(), &pmcBefore, sizeof(pmcBefore))) {
		beforeBytes = int64(pmcBefore.WorkingSetSize);
	}
#endif
	ClearAestheticsRuntimeCaches();
	for (const auto &fn : ExternalPurgers()) {
		if (fn) fn();
	}
#ifdef Q_OS_WIN
	EmptyWorkingSet(GetCurrentProcess());
	PROCESS_MEMORY_COUNTERS pmcAfter{};
	if (GetProcessMemoryInfo(GetCurrentProcess(), &pmcAfter, sizeof(pmcAfter))) {
		const int64 afterBytes = int64(pmcAfter.WorkingSetSize);
		return std::max<int64>(0, beforeBytes - afterBytes);
	}
#endif
	return 0;
}

void ShowProfileMenuAndRamBox(not_null<Window::SessionController*> controller) {
	EnsureStateLoaded();
	const auto weakCtrl = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Меню профиля, контекстное меню и ОЗУ"_q));
		box->setWidth(st::boxWideWidth);
		const QPointer<Ui::GenericBox> weakBox = box.get();
		const auto container = box->verticalLayout();

		Ui::AddSubsectionTitle(container, rpl::single(u"Компактность меню профиля и сообщений (b3874–b3878)"_q));

		const auto hideCryptoCheck = box->addRow(object_ptr<Ui::Checkbox>(
			container,
			u"Скрыть 4 крипто-кошелька (Tonkeeper, Gram, CryptoBot, xRocket) из меню профиля"_q,
			IsCryptoProfileActionsHidden(),
			st::defaultCheckbox));

		const auto collapseMenuCheck = box->addRow(object_ptr<Ui::Checkbox>(
			container,
			u"Свернуть действия MediaTok и Подарки/NFT в одно компактное подменю «MediaTok»"_q,
			IsCollapsedNftGiftsMenuEnabled(),
			st::defaultCheckbox));

		const auto cleanMsgMenuCheck = box->addRow(object_ptr<Ui::Checkbox>(
			container,
			u"Скрыть «Ghost-черновик» и «Аудит Prompt Injection» из меню сообщения"_q,
			IsPromptInjectionContextHidden(),
			st::defaultCheckbox));

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Оптимизация памяти (RAM Purger)"_q));

		container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(u"Очистить кэши 4K-обоев, баннеров, текстур OKLCH и сжать Working Set ОЗУ"_q),
			st::infoProfileButton))->setClickedCallback([=] {
			const int64 freed = PurgeMediaTokRamCaches();
			if (const auto c = weakCtrl.get()) {
				if (freed > 1024 * 1024) {
					c->showToast(u"Кэши очищены, освобождено %1 МБ ОЗУ"_q.arg(freed / (1024 * 1024)));
				} else {
					c->showToast(u"Кэши 4K-обоев, баннеров и OKLCH-текстур очищены"_q);
				}
			}
		});

		box->addButton(tr::lng_settings_save(), [=] {
			SetCryptoProfileActionsHidden(hideCryptoCheck->checked());
			SetCollapsedNftGiftsMenuEnabled(collapseMenuCheck->checked());
			SetPromptInjectionContextHidden(cleanMsgMenuCheck->checked());
			if (const auto c = weakCtrl.get()) {
				c->showToast(u"Настройки меню профиля и сообщений сохранены"_q);
			}
			if (weakBox) weakBox->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { if (weakBox) weakBox->closeBox(); });
	}));
}

} // namespace MediaTok
