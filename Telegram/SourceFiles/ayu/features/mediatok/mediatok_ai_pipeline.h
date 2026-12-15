// This is part of MediaTok Desktop — Unified 5-Level AI Security, Quota, Style & Lead Pipeline.
//   Level 1 (#4532): Burst-Message Coalescer + UTF-16 Entity Shift + Typing Hold Debounce
//   Level 2 (#4536): 5-Echelon Indirect Prompt Injection Sandbox (NFKC + Unicode Tags + 128-bit Nonce + DLP)
//   Level 3 (#4527): Multi-Provider AI Quota & Cost Firewall (Int64 NanoUSD + DPAPI + SQLite Ledger + Fallback)
//   Level 4 (#4518): Personal Style Twin Drafts (3 Clusters + 18-Metric Fingerprint + Local Ghost-Draft)
//   Level 5 (#4505): Inbound Lead Qualifier Agent (Quarantine + Split-Trust KB + Split-Brain & Anti-Ban Pacing)
#pragma once

#include "api/api_common.h"
#include "base/basic_types.h"
#include "data/data_types.h"
#include "scheme.h"
#include "ui/text/text_entity.h"

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

class History;
class HistoryItem;
class PeerData;
class UserData;

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace MediaTok::AiPipeline {

// ============================================================================
// Level 1 (#4532): Burst-Message Coalescer
// ============================================================================

struct CoalescableMessage {
	int32 msgId = 0;
	int64 peerId = 0;
	int64 authorId = 0;
	int64 threadId = 0;
	bool isOutgoing = false;
	bool isGroupChat = false;
	int32 timestamp = 0;
	int32 replyToMsgId = 0;
	bool isForwarded = false;
	bool isServiceOrIncompatibleMedia = false;
	QString authorName;
	QString text;
	EntitiesInText entities;
};

struct CoalescedBurst {
	int32 anchorMsgId = 0;
	std::vector<int32> messageIds;
	std::vector<int32> hiddenIntermediateIds;
	int64 peerId = 0;
	int64 authorId = 0;
	int64 threadId = 0;
	bool isOutgoing = false;
	int32 firstTimestamp = 0;
	int32 lastTimestamp = 0;
	QString authorName;
	QString stitchedText;
	EntitiesInText shiftedEntities;

	[[nodiscard]] int count() const {
		return int(messageIds.size());
	}
	[[nodiscard]] bool isMultiMessage() const {
		return messageIds.size() > 1;
	}
};

struct BurstCoalescerConfig {
	bool aiCoalescingEnabled = true;
	bool visualBubbleCollapseEnabled = false;
	int32 maxGapPrivateSec = 45;
	int32 maxGapGroupSec = 20;
	int32 autoCapMaxGapSec = 6;
	int autoCapPrevMaxChars = 25;
	int maxBurstMessages = 25;
	double quietWindowSec = 2.8;
	double typingHoldWindowSec = 8.0;
	double maxWaitCeilingSec = 12.0;
};

[[nodiscard]] BurstCoalescerConfig GetBurstConfig();
void UpdateBurstConfig(Fn<void(BurstCoalescerConfig &)> mutator);

[[nodiscard]] std::vector<CoalescedBurst> CoalesceMessages(
	const std::vector<CoalescableMessage> &messages,
	const BurstCoalescerConfig &cfg = GetBurstConfig());

[[nodiscard]] std::vector<CoalescedBurst> CoalesceHistoryItems(
	const std::vector<not_null<HistoryItem*>> &chronologicalItems,
	const BurstCoalescerConfig &cfg = GetBurstConfig());

// ============================================================================
// Level 2 (#4536): 5-Echelon Indirect Prompt Injection Sandbox
// ============================================================================

enum class TaintLevel {
	TrustedOwner,
	UntrustedExternalPeer,
};

struct SanitizedInput {
	QString cleanText;
	int strippedUnicodeTagChars = 0;
	int strippedInvisibleChars = 0;
	QStringList suspiciousHiddenUrls;
};

struct SpotlightEnvelope {
	QString nonceHex;
	QString openTag;
	QString closeTag;
	QString wrappedUserContent;
	QString systemBoundaryInstruction;
};

struct InjectionScanResult {
	int riskScore = 0;
	bool isBlocked = false;
	QStringList matchedSignals;
	QString sanitizedPreview;
};

[[nodiscard]] SanitizedInput SanitizeUntrustedInput(
	const QString &raw,
	const QStringList &hiddenUrls = {});

[[nodiscard]] QString GenerateNonce128Hex();

[[nodiscard]] SpotlightEnvelope WrapUntrustedWithNonce128(const QString &raw);

[[nodiscard]] InjectionScanResult ScanInjectionRisk(
	const QString &raw,
	const QStringList &hiddenUrls = {},
	int depth = 0);

[[nodiscard]] QString FilterOutboundDlp(
	const QString &rawOutput,
	bool strictAutonomousLeadReply = false,
	const QStringList &allowedPublicLinks = {});

// ============================================================================
// Level 3 (#4527): Multi-Provider AI Quota & Cost Firewall (Int64 NanoUSD)
// ============================================================================

inline constexpr int64 kOneUsdInNano = 1'000'000'000LL;
inline constexpr int64 kOneCentInNano = 10'000'000LL;

enum class AiProviderKind {
	Gemini,
	OpenAI,
	Anthropic,
	DeepSeek,
	OpenRouter,
	LocalOllama,
};

enum class AiFeatureTag {
	Translate,
	Tldr,
	LeadAgent,
	StyleTwin,
	Manual,
};

struct ParsedUsageBilling {
	int64 inputTokens = 0;
	int64 cachedTokens = 0;
	int64 outputTokens = 0;
	int64 reasoningTokens = 0;
	int64 exactCostNanoUsd = 0;
};

struct ReservationTicket {
	QString ticketId;
	int32 dayYyyymmdd = 0;
	AiProviderKind provider = AiProviderKind::Gemini;
	QString modelId;
	AiFeatureTag feature = AiFeatureTag::Manual;
	QString keyFingerprint8;
	int64 reservedNanoUsd = 0;
	int64 startedAtMs = 0;
	bool valid = false;
};

struct AiCallResult {
	QString text;
	QString error;
	AiProviderKind providerUsed = AiProviderKind::LocalOllama;
	QString modelUsed;
	int64 costNanoUsd = 0;
	bool usedLocalFallback = false;
};

struct LedgerEntry {
	int64 id = 0;
	int64 tsUnix = 0;
	int32 dayYyyymmdd = 0;
	QString providerId;
	QString keyFingerprint8;
	QString modelId;
	QString featureTag;
	QString peerIdHash;
	int64 inputTokens = 0;
	int64 cachedTokens = 0;
	int64 outputTokens = 0;
	int64 reasoningTokens = 0;
	int64 costNanoUsd = 0;
	int64 latencyMs = 0;
	QString fallbackReason;
};

[[nodiscard]] QString ProviderIdString(AiProviderKind kind);
[[nodiscard]] QString ProviderDisplayTitle(AiProviderKind kind);
[[nodiscard]] QString FormatNanoUsdDisplay(int64 nanoUsd);
[[nodiscard]] std::optional<int64> ParseDecimalUsdToNano(const QString &raw);

void SaveEncryptedApiKey(AiProviderKind provider, const QString &plainKey);
[[nodiscard]] QString LoadEncryptedApiKey(AiProviderKind provider);

[[nodiscard]] ParsedUsageBilling ParseProviderUsage(
	AiProviderKind provider,
	const QString &model,
	const QJsonObject &responseObj);

[[nodiscard]] ReservationTicket ReservePreFlight(
	AiProviderKind provider,
	const QString &model,
	AiFeatureTag feature,
	int estimatedInputUtf8Bytes,
	int64 requestedMaxOutputTokens = 512,
	const QString &explicitApiKey = QString());

void SettlePostFlight(
	ReservationTicket &ticket,
	const ParsedUsageBilling *usage,
	int64 peerId = 0,
	int httpStatusCode = 200,
	int64 retryAfterSec = 0,
	const QString &fallbackReason = QString());

[[nodiscard]] int64 TodaySpentNanoUsd();
[[nodiscard]] int64 DailyBudgetNanoUsd();
void SetDailyBudgetNanoUsd(int64 budgetNano);
void ResetKeyCooldowns();
[[nodiscard]] std::vector<LedgerEntry> RecentLedgerEntries(int limit = 25);

void ExecuteRoutedChatAsync(
	const QString &systemPrompt,
	const QString &userPrompt,
	AiFeatureTag feature,
	TaintLevel taint,
	int64 peerId,
	bool requireJsonObject,
	int64 maxOutputTokens,
	Fn<QString(const QString &)> offlineFallback,
	Fn<void(AiCallResult)> callback);

// ============================================================================
// Level 4 (#4518): Personal Style Twin & Local Ghost-Draft (No Cloud saveDraft)
// ============================================================================

enum class PeerStyleCluster {
	Friends,
	Team,
	Clients,
};

struct StyleFingerprint {
	PeerStyleCluster cluster = PeerStyleCluster::Friends;
	int sampleCount = 0;
	double lowercaseStartRatio = 0.0;      // 1
	double omitTrailingDotRatio = 0.0;     // 2
	double singleParenSmileRate = 0.0;     // 3
	double multiParenSmileRate = 0.0;      // 4
	double exclamationRate = 0.0;          // 5
	double questionRate = 0.0;             // 6
	double ellipsisRate = 0.0;             // 7
	double dashConnectorRate = 0.0;        // 8
	double pronounFormalityScore = 0.0;    // 9
	int medianCharLength = 42;             // 10
	int p90CharLength = 120;               // 11
	double newlineBurstRatio = 0.0;        // 12
	double avgWordsPerMessage = 7.0;       // 13
	double commaDensityPer100Chars = 1.2;  // 14
	double codeAndTechTokenRate = 0.0;     // 15
	double capsEmphasisRate = 0.0;         // 16
	QString greetingPattern;               // 17
	QStringList signatureLexicon;          // 18
};

[[nodiscard]] QString ClusterDisplayTitle(PeerStyleCluster cluster);
[[nodiscard]] QString StripEmojiScalars(const QString &input);
[[nodiscard]] StyleFingerprint ComputeStyleFingerprint(
	PeerStyleCluster cluster,
	const QStringList &outgoingSamples);
[[nodiscard]] QString ApplyStyleFingerprintPostProcess(
	const QString &rawDraft,
	const StyleFingerprint &fp);

void SetManualPeerCluster(int64 dialogId, std::optional<PeerStyleCluster> cluster);
[[nodiscard]] PeerStyleCluster ClassifyHistoryCluster(not_null<History*> history);
void IngestOutgoingMessageForStyleTwin(
	not_null<History*> history,
	const QString &outgoingText,
	bool isForwarded = false);
[[nodiscard]] int BatchIndexLocalOutgoingStyle(not_null<Main::Session*> session);
[[nodiscard]] QString ExportCleanLoRaDatasetJsonl(PeerStyleCluster cluster, int *outPairCount = nullptr);

// Writes strictly to `History::setLocalDraft` without calling `Api::SaveDraftToCloud`.
void ApplyLocalGhostDraftToHistory(
	not_null<History*> history,
	const QString &draftText,
	MsgId topicRootId = MsgId(0));

void GenerateLocalGhostDraftForHistory(
	not_null<Window::SessionController*> controller,
	not_null<History*> history,
	std::optional<PeerStyleCluster> forcedCluster = std::nullopt);

// ============================================================================
// Level 5 (#4505): Inbound Lead Qualifier Agent & Runtime Hooks
// ============================================================================

void OnAiPipelineIncomingMessage(not_null<HistoryItem*> item);
void OnAiPipelineUserTyping(
	not_null<History*> history,
	not_null<UserData*> user,
	const MTPSendMessageAction &action);
void NotifyOwnerManualActivity(not_null<History*> history);
void NotifyMtprotoFloodError(const QString &errorType);

[[nodiscard]] bool HandleAiPipelineOutgoingCommand(
	not_null<Window::SessionController*> controller,
	Api::MessageToSend &message);

// Native Settings & Inspector Boxes (Zero Emojis)
void ShowAiPipelineHubBox(
	not_null<Window::SessionController*> controller,
	PeerData *peer = nullptr);
void ShowAiFirewallSettingsBox(not_null<Window::SessionController*> controller);
void ShowStyleTwinSettingsBox(
	not_null<Window::SessionController*> controller,
	History *activeHistory = nullptr);
void ShowLeadQualifierSettingsBox(not_null<Window::SessionController*> controller);
void ShowPromptInjectionAuditBox(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);

} // namespace MediaTok::AiPipeline
