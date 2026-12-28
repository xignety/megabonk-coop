#pragma once

#include <cstdint>

namespace mbcoop::challenges {

// Initializes the 8 built-in Co-op Challenges inside CoopState.
void InitDefaults();

// Resets progress for a fresh co-op run.
void ResetForNewRun();

// Updates time/proximity/level-based challenges (called on host or solo preview).
void Tick(float dtSeconds, double nowSeconds);

// Gameplay event hooks
void OnEnemyKilled(double nowSeconds);
void OnBossKilled(double nowSeconds);
void OnSharedItemGranted(double nowSeconds);
void OnPlayerDied(uint8_t slot, double nowSeconds);

// Apply authoritative host challenge sync packet on clients.
void ApplyNetworkSync(uint8_t completedMask, uint8_t failedMask,
                      uint32_t teamKills, uint32_t teamBossKills,
                      uint32_t teamSharedItems, float runAliveSeconds,
                      float squadCloseSeconds, double nowSeconds);

// Builds bitmasks for network broadcast.
uint8_t GetCompletedMask();
uint8_t GetFailedMask();

} // namespace mbcoop::challenges
