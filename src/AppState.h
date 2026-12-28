#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

// The state is changed by the keyboard and the profile list, and read by every connection's own thread.
class AppState {
private:
    static std::atomic<int> g_activeProfile;
    static std::atomic<bool> g_forwardingKeys;
    static std::atomic<bool> g_releasingKeys;
    static std::vector<int> g_connectedProfiles;
    static std::vector<std::string> g_profileNames;
    static std::recursive_mutex g_mutex;

    static void ActivateProfile(int profileIndex);
    static void StopForwarding();
    static void ReleaseAllKeys();
    static void AnnounceProfile(int profileIndex);
    static std::string ProfileName(int profileIndex);

public:
    static bool IsSendingKeys();
    static void SetActiveProfile(int profileIndex);
    static void ToggleForwarding();
    static void CycleProfile(int step);  // 1 for the next connected computer, -1 for the previous one
    static void SetConnectedProfiles(const std::vector<int>& indices, const std::vector<std::string>& names);
    // Keeps the active profile when a profile before it is deleted and the ones after it move up.
    static void ProfileRemoved(int profileIndex);
    // Two profiles have taken each other's place. The active one stays active, and goes on getting the keys.
    static void ProfilesSwapped(int a, int b);
    static bool IsReleasingKeys();
    static int GetActiveProfile();
};
