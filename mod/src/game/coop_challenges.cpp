#include "game/coop_challenges.h"
#include "core/coop_state.h"

#include <cmath>

namespace mbcoop::challenges {

namespace {

void SyncMasksToListLocked(CoopState& st) {
    for (auto& ch : st.challenges) {
        ch.enabled = ((st.settings.enabledChallengeMask & (1u << ch.id)) != 0);
    }
}

void MarkCompleteLocked(CoopState& st, CoopChallengeProgress& ch, double nowSeconds) {
    if (!ch.enabled || ch.completed || ch.failed) return;
    ch.completed = true;
    ch.current = ch.target;
    st.PushToastLocked("[CO-OP CHALLENGE COMPLETE] " + ch.title + "!", nowSeconds, 0xFF55FF88);
}

void RecomputeProgressLocked(CoopState& st, double nowSeconds) {
    if (!st.settings.coopChallengesEnabled) return;
    SyncMasksToListLocked(st);

    // Find lowest level among active players for the Squad Level 20 challenge
    uint32_t minSquadLevel = 9999;
    int activePlayers = 0;
    for (const auto& p : st.players) {
        if (p.active) {
            ++activePlayers;
            if (static_cast<uint32_t>(p.level) < minSquadLevel) {
                minSquadLevel = static_cast<uint32_t>(p.level);
            }
        }
    }
    if (activePlayers == 0) minSquadLevel = 0;

    for (auto& ch : st.challenges) {
        if (!ch.enabled || ch.completed || ch.failed) continue;
        switch (ch.id) {
            case 0: // Squad Slaughter: 250 team kills
                ch.current = st.teamKills;
                break;
            case 1: // Horde Breakers: 1000 team kills
                ch.current = st.teamKills;
                break;
            case 2: // Boss Busters: 1 stage boss kill
                ch.current = st.teamBossKills;
                break;
            case 3: // Pack Tactics: 120s within 25m of a friend
                ch.current = static_cast<uint32_t>(st.squadCloseSeconds);
                break;
            case 4: // Untouchable Squad: survive 300s with 0 deaths
                if (st.anyPlayerDiedThisRun) {
                    ch.failed = true;
                    st.PushToastLocked("[CHALLENGE FAILED] " + ch.title + " (teammate fell!)", nowSeconds, 0xFF6666FF);
                    continue;
                }
                ch.current = static_cast<uint32_t>(st.runAliveSeconds);
                break;
            case 5: // Loot Goblin Pact: share 15 items
                ch.current = st.teamSharedItems;
                break;
            case 6: // Power Surge: every player >= level 20
                ch.current = minSquadLevel;
                break;
            case 7: // Marathon Bonkers: survive 600s
                ch.current = static_cast<uint32_t>(st.runAliveSeconds);
                break;
            default:
                break;
        }
        if (ch.current >= ch.target) {
            MarkCompleteLocked(st, ch, nowSeconds);
        }
    }
}

} // namespace

void InitDefaults() {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.challenges = {
        {0, "Squad Slaughter",   "Eliminate 250 enemies together as a team",             0, 250,  true, false, false},
        {1, "Horde Breakers",    "Eliminate 1,000 enemies together as a team",           0, 1000, true, false, false},
        {2, "Boss Busters",      "Defeat a Stage Boss together in co-op",                0, 1,    true, false, false},
        {3, "Pack Tactics",      "Stay within 25m of a friend for 120 seconds total",    0, 120,  true, false, false},
        {4, "Untouchable Squad", "Survive 5 minutes without any teammate dying",         0, 300,  true, false, false},
        {5, "Loot Goblin Pact",  "Share 15 items across the squad (Shared Items ON)",    0, 15,   true, false, false},
        {6, "Power Surge",       "Reach Level 20 on every active squad member",          0, 20,   true, false, false},
        {7, "Marathon Bonkers",  "Survive 10 minutes together in a co-op run",           0, 600,  true, false, false}
    };
}

void ResetForNewRun() {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.teamKills = 0;
    st.teamBossKills = 0;
    st.teamSharedItems = 0;
    st.runAliveSeconds = 0.0f;
    st.squadCloseSeconds = 0.0f;
    st.anyPlayerDiedThisRun = false;
    for (auto& ch : st.challenges) {
        ch.current = 0;
        ch.completed = false;
        ch.failed = false;
    }
}

void Tick(float dtSeconds, double nowSeconds) {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (!st.settings.coopChallengesEnabled) return;
    if (st.mode == SessionMode::Offline) return;

    // Only advance timers while at least the local player is in an active run
    if (!st.players[st.localSlot].inRun) return;

    // Only host advances authoritative timers (clients receive sync packets)
    bool isHost = (st.mode == SessionMode::P2PHost);
    if (!isHost) return;

    st.runAliveSeconds += dtSeconds;

    // Check if any pair of active alive players are within 25m of each other
    bool squadClose = false;
    for (int i = 0; i < kMaxPlayers && !squadClose; ++i) {
        if (!st.players[i].active || st.players[i].isDead || !st.players[i].inRun) continue;
        for (int j = i + 1; j < kMaxPlayers; ++j) {
            if (!st.players[j].active || st.players[j].isDead || !st.players[j].inRun) continue;
            float dx = st.players[i].position.x - st.players[j].position.x;
            float dz = st.players[i].position.z - st.players[j].position.z;
            if ((dx * dx + dz * dz) <= (25.0f * 25.0f)) {
                squadClose = true;
                break;
            }
        }
    }
    if (squadClose) {
        st.squadCloseSeconds += dtSeconds;
    }

    RecomputeProgressLocked(st, nowSeconds);
}

void OnEnemyKilled(double nowSeconds) {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (!st.settings.coopChallengesEnabled) return;
    st.teamKills += 1;
    RecomputeProgressLocked(st, nowSeconds);
}

void OnBossKilled(double nowSeconds) {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (!st.settings.coopChallengesEnabled) return;
    st.teamBossKills += 1;
    RecomputeProgressLocked(st, nowSeconds);
}

void OnSharedItemGranted(double nowSeconds) {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (!st.settings.coopChallengesEnabled) return;
    st.teamSharedItems += 1;
    RecomputeProgressLocked(st, nowSeconds);
}

void OnPlayerDied(uint8_t /*slot*/, double nowSeconds) {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (!st.settings.coopChallengesEnabled) return;
    st.anyPlayerDiedThisRun = true;
    RecomputeProgressLocked(st, nowSeconds);
}

void ApplyNetworkSync(uint8_t completedMask, uint8_t failedMask,
                      uint32_t teamKills, uint32_t teamBossKills,
                      uint32_t teamSharedItems, float runAliveSeconds,
                      float squadCloseSeconds, double nowSeconds) {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);

    st.teamKills = teamKills;
    st.teamBossKills = teamBossKills;
    st.teamSharedItems = teamSharedItems;
    st.runAliveSeconds = runAliveSeconds;
    st.squadCloseSeconds = squadCloseSeconds;

    for (auto& ch : st.challenges) {
        bool wasDone = ch.completed;
        bool nowDone = (completedMask & (1u << ch.id)) != 0;
        bool nowFail = (failedMask & (1u << ch.id)) != 0;
        ch.completed = nowDone;
        ch.failed = nowFail;
        if (nowDone && !wasDone) {
            st.PushToastLocked("[CO-OP CHALLENGE COMPLETE] " + ch.title + "!", nowSeconds, 0xFF55FF88);
        }
    }
    RecomputeProgressLocked(st, nowSeconds);
}

uint8_t GetCompletedMask() {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    uint8_t mask = 0;
    for (const auto& ch : st.challenges) {
        if (ch.completed) mask |= static_cast<uint8_t>(1u << ch.id);
    }
    return mask;
}

uint8_t GetFailedMask() {
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    uint8_t mask = 0;
    for (const auto& ch : st.challenges) {
        if (ch.failed) mask |= static_cast<uint8_t>(1u << ch.id);
    }
    return mask;
}

} // namespace mbcoop::challenges
