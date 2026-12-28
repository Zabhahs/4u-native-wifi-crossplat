// Derived from Azahar src/core/hle/service/frd/frd.cpp, src/core/hle/service/frd/frd.h and
// src/core/hle/service/frd/frd_u.cpp at 5f3306d13cab40bbd5cf38f2cf3ae8b6e6eedca6 (GPL-2.0-or-later:
// each of them says "GPLv2 or any later version"): the command table of frd:u with its session
// limit, the layouts (FriendKey, MyPresence, Profile, Game, Comment) and the stubbed answers of the
// commands, and the 500 ms login delay.
// Copyright 2015-2024 Citra Emulator Project / Azahar Emulator Project (frd.cpp)
// Copyright 2015-2025 Citra Emulator Project / Azahar Emulator Project (frd.h)
// Copyright 2014 Citra Emulator Project (frd_u.cpp)
//
// frd:u (N1-19): the friends list, as Azahar stubs it: nobody is a friend, nothing is online.
//  - HasLoggedIn and IsOnline answer whether Login has completed. Login keeps the event the game
//    passes and, 500 ms of game time later (timer queue, exact in ticks), sets "logged in" and signals
//    the event; it replies at once. The state is shared by all the sessions, as Azahar's Module.
//  - GetMyFriendKey, GetMyPresence, GetFriendKeyList, GetFriendProfile and GetFriendAttributeFlags
//    answer zeros (0 friends); UnscrambleLocalFriendCode answers zeros; SetClientSdkVersion and
//    GetLastResponseResult succeed.
//  - Every other entry of Azahar's table is a nullptr there (Logout, GetMyPassword, GetFriendPresence,
//    GetFriendScreenName, UpdateGameMode, AttachToEventNotification, GetEventNotification,
//    ResultToErrorCode, RequestGameAuthentication, ...): answered as unknown commands.
//
// Not implemented here (answered as unknown commands, which differs from Azahar; the game does not
// send them): GetMyScreenName (Azahar reads the user name from the cfg username block, owned by the
// cfg service) and GetMyMii (Azahar builds its standard Mii and a CRC-16 around it).
//
// With --internet (soc_u.cpp's option) and the player's own identity in the user folder (nasc.h), the service logs
// in for real: GetMyFriendKey and GetMyPassword answer the account's principal id and password, and
// RequestGameAuthentication asks the account server (NASC) for the game's server and token on a host thread, then
// signals the game's event, whatever the outcome; GetGameAuthenticationData gives it. The commands the game's code
// has and Azahar does not answer get an explicit answer: nobody is a friend and nothing happened. Without an
// identity the login is refused (event signalled, error answered) and the rest is as without --internet.
// The layouts of these commands are libctru's (frd.h, frd.c), a public interface.
// shortcut: no friends server session (friend list, presence, friends' halls), add its NEX client when playing with
// friends only is wanted. The Login that the game sees is the account being there.
//
// Departures from Azahar: a structure whose size the game declares differently from the number of
// keys is not asserted (Azahar's ASSERT aborts); the reply is built from the declared count.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <ctime>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "../../common/utf8.h"
#include "mh4n/cfg.h"
#include "mh4n/clock.h"
#include "mh4n/ipc.h"
#include "mh4n/kernel.h"
#include "mh4n/loader.h"
#include "mh4n/log.h"
#include "mh4n/registry.h"
#include "mh4n/runtime.h"
#include "mh4n/scheduler.h"
#include "mh4n/service.h"
#include "nasc.h"

namespace mh4n {

namespace {

constexpr const char* kLog = "Service.FRD";

constexpr u32 kFriendKeySize = 16;       // FriendKey: friend_id, unknown, friend_code
constexpr u32 kMyPresenceSize = 0x12C;
constexpr u32 kScrambledFriendCodeSize = 12;
constexpr u32 kFriendCodeSize = 8;
constexpr u32 kProfileSize = 8;
constexpr int kLoginDelayMs = 500;
constexpr u32 kFriendPresenceSize = 0x30;
constexpr u32 kScreenNameSize = 22;
constexpr u32 kNotificationEventSize = 0x18;
constexpr u32 kApproachContextSize = 0x200;
constexpr u32 kServiceLocatorDataSize = 0x198;
constexpr u32 kModuleFrd = 49;
constexpr u32 kErrorCodeBase = 20000;  // 002-xxxx, how the console shows a NASC code

constexpr Result NascError(u32 nasc_result) {
    return MakeResult(nasc_result, kModuleFrd, 11, 25);  // Internal, Status
}

// What the host thread of a login leaves for the scheduler thread. It holds no kernel object, so a run can end
// while the account server is still being waited for.
struct NascAnswer {
    std::atomic<bool> done{false};
    HttpsResponse response;
};

// The Module of Azahar: shared by every session.
struct FrdState {
    bool logged_in = false;
    std::shared_ptr<Event> login_event;

    // --internet
    bool internet = false;
    std::optional<frd::OnlineIdentity> identity;
    u64 title_id = 0;
    frd::GameAuthenticationData authentication;
    std::shared_ptr<NascAnswer> pending;  // the newest RequestGameAuthentication's, until it is answered
    std::shared_ptr<Event> pending_event;
    Result last_response = kResultSuccess;
    std::shared_ptr<Event> notification_event;  // never signalled: nothing happens to no friends
};

std::string DeviceTime() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[16];
    std::strftime(text, sizeof(text), "%y%m%d%H%M%S", &local);
    return text;
}

void AwaitLogin(Kernel& kernel, std::shared_ptr<FrdState> state, std::shared_ptr<NascAnswer> answer) {
    kernel.ScheduleAt(kernel.NowTicks() + NsToTicks(10000000), [&kernel, state, answer] {
        if (state->pending != answer) return;  // a newer request took its place
        if (!answer->done) return AwaitLogin(kernel, state, answer);
        state->pending = nullptr;
        state->authentication = frd::ParseLoginResponse(answer->response);
        const u32 code = state->authentication.nasc_result;
        state->last_response = code == 1 ? kResultSuccess : NascError(code);
        if (code == 1) {
            MH4N_LOG(Info, kLog, "the account server let the game in");
        } else {
            MH4N_LOG(Error, kLog, "the account server did not let the game in: NASC code {} (999: no usable answer), "
                     "HTTP status {} (0: no connection)", code, answer->response.status);
        }
        if (const std::shared_ptr<Event> event = std::move(state->pending_event)) event->Signal();
    });
}

class FrdU final : public Service {
public:
    explicit FrdU(ServiceContext& context)
        : Service(context, "frd:u"), state_(context.State<FrdState>("frd:u")) {
        Register(0x0001, "HasLoggedIn", &FrdU::HasLoggedIn);
        Register(0x0002, "IsOnline", &FrdU::IsOnline);
        Register(0x0003, "Login", &FrdU::Login);
        Register(0x0004, "Logout");
        Register(0x0005, "GetMyFriendKey", &FrdU::GetMyFriendKey);
        Register(0x0006, "GetMyPreference", &FrdU::GetMyPreference);
        Register(0x0007, "GetMyProfile", &FrdU::GetMyProfile);
        Register(0x0008, "GetMyPresence", &FrdU::GetMyPresence);
        Register(0x0009, "GetMyScreenName");
        Register(0x000A, "GetMyMii");
        Register(0x000B, "GetMyLocalAccountId");
        Register(0x000C, "GetMyPlayingGame", &FrdU::GetMyPlayingGame);
        Register(0x000D, "GetMyFavoriteGame", &FrdU::GetMyFavoriteGame);
        Register(0x000E, "GetMyNcPrincipalId");
        Register(0x000F, "GetMyComment", &FrdU::GetMyComment);
        Register(0x0010, "GetMyPassword");
        Register(0x0011, "GetFriendKeyList", &FrdU::GetFriendKeyList);
        Register(0x0012, "GetFriendPresence");
        Register(0x0013, "GetFriendScreenName");
        Register(0x0014, "GetFriendMii");
        Register(0x0015, "GetFriendProfile", &FrdU::GetFriendProfile);
        Register(0x0016, "GetFriendRelationship");
        Register(0x0017, "GetFriendAttributeFlags", &FrdU::GetFriendAttributeFlags);
        Register(0x0018, "GetFriendPlayingGame");
        Register(0x0019, "GetFriendFavoriteGame");
        Register(0x001A, "GetFriendInfo");
        Register(0x001B, "IsIncludedInFriendList");
        Register(0x001C, "UnscrambleLocalFriendCode", &FrdU::UnscrambleLocalFriendCode);
        Register(0x001D, "UpdateGameModeDescription");
        Register(0x001E, "UpdateGameMode");
        Register(0x001F, "SendInvitation");
        Register(0x0020, "AttachToEventNotification");
        Register(0x0021, "SetNotificationMask");
        Register(0x0022, "GetEventNotification");
        Register(0x0023, "GetLastResponseResult", &FrdU::GetLastResponseResult);
        Register(0x0024, "PrincipalIdToFriendCode");
        Register(0x0025, "FriendCodeToPrincipalId");
        Register(0x0026, "IsValidFriendCode");
        Register(0x0027, "ResultToErrorCode");
        Register(0x0028, "RequestGameAuthentication");
        Register(0x0029, "GetGameAuthenticationData");
        Register(0x002A, "RequestServiceLocator");
        Register(0x002B, "GetServiceLocatorData");
        Register(0x002C, "DetectNatProperties");
        Register(0x002D, "GetNatProperties");
        Register(0x002E, "GetServerTimeInterval");
        Register(0x002F, "AllowHalfAwake");
        Register(0x0030, "GetServerTypes");
        Register(0x0031, "GetFriendComment");
        Register(0x0032, "SetClientSdkVersion", &FrdU::SetClientSdkVersion);
        Register(0x0033, "GetMyApproachContext");
        Register(0x0034, "AddFriendWithApproach");
        Register(0x0035, "DecryptApproachContext");
        if (state_->internet) {
            Register(0x0004, "Logout", &FrdU::Logout);
            Register(0x0010, "GetMyPassword", &FrdU::GetMyPassword);
            Register(0x0012, "GetFriendPresence", &FrdU::GetFriendPresence);
            Register(0x0013, "GetFriendScreenName", &FrdU::GetFriendScreenName);
            Register(0x001E, "UpdateGameMode", &FrdU::UpdateGameMode);
            Register(0x0020, "AttachToEventNotification", &FrdU::AttachToEventNotification);
            Register(0x0022, "GetEventNotification", &FrdU::GetEventNotification);
            Register(0x0027, "ResultToErrorCode", &FrdU::ResultToErrorCode);
            Register(0x0028, "RequestGameAuthentication", &FrdU::RequestGameAuthentication);
            Register(0x0029, "GetGameAuthenticationData", &FrdU::GetGameAuthenticationData);
            Register(0x002A, "RequestServiceLocator", &FrdU::RequestServiceLocator);
            Register(0x002B, "GetServiceLocatorData", &FrdU::GetServiceLocatorData);
            Register(0x0033, "GetMyApproachContext", &FrdU::GetMyApproachContext);
            Register(0x0034, "AddFriendWithApproach", &FrdU::AddFriendWithApproach);
        }
    }

private:
    static std::vector<u8> Zeros(u64 size) {
        return std::vector<u8>(static_cast<std::size_t>(std::min<u64>(size, 0x3FFFF)), 0);
    }

    // Outputs: result, logged in (0/1).
    void HasLoggedIn(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(2, 0);
        reply.Push(kResultSuccess);
        reply.Push(state_->logged_in);
    }
    void IsOnline(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(2, 0);
        reply.Push(kResultSuccess);
        reply.Push(state_->logged_in);
    }

    // Inputs: the event to signal when the login is done (a handle). Outputs: result. The login takes
    // 500 ms of game time.
    void Login(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        state_->login_event = request.PopObject<Event>();
        const std::shared_ptr<FrdState> state = state_;
        Kernel& kernel = Context().GetKernel();
        kernel.ScheduleAt(kernel.NowTicks() + NsToTicks(kLoginDelayMs * 1000000ull), [state] {
            state->logged_in = true;
            state->last_response = kResultSuccess;
            if (state->login_event) {
                state->login_event->Signal();
            }
        });
        request.MakeReply(1, 0).Push(kResultSuccess);
    }

    // Outputs: result, FriendKey (friend_id, unknown, friend_code): all zero without an online identity.
    void GetMyFriendKey(Request& request) {
        const u32 pid = state_->identity ? state_->identity->pid : 0;
        if (pid == 0) MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(5, 0);
        reply.Push(kResultSuccess);
        reply.Push<u32>(pid);
        reply.Push<u32>(0);
        reply.Push<u64>(pid != 0 ? frd::FriendCode(pid) : 0);
    }

    // Outputs: result, public mode 1, show game 1, show history 0.
    void GetMyPreference(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(4, 0);
        reply.Push(kResultSuccess);
        reply.Push<u32>(1);
        reply.Push<u32>(1);
        reply.Push<u32>(0);
    }

    // Outputs: result, Profile{region 1, country 1, area 1, language 1, platform 1} (8 bytes).
    void GetMyProfile(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(3, 0);
        reply.Push(kResultSuccess);
        reply.Push<u32>(0x01010101);
        reply.Push<u32>(0x00000001);
    }

    // Outputs: result; the 0x12C bytes of MyPresence (zeros) as static buffer 0.
    void GetMyPresence(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(1, 2);
        reply.Push(kResultSuccess);
        reply.PushStaticBuffer(Zeros(kMyPresenceSize), 0);
    }

    // Both: result, Game{title id 0x0004000E00030700, version 1} (16 bytes).
    void PushGame(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(5, 0);
        reply.Push(kResultSuccess);
        reply.Push<u64>(0x0004000E00030700ull);
        reply.Push<u32>(1);
        reply.Push<u32>(0);
    }
    void GetMyPlayingGame(Request& request) { PushGame(request); }
    void GetMyFavoriteGame(Request& request) { PushGame(request); }

    // Outputs: result, Comment{"Hey!"} (0x20 bytes of UTF-16), 0.
    void GetMyComment(Request& request) {
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(10, 0);
        reply.Push(kResultSuccess);
        reply.Push<u32>(u'H' | (u'e' << 16));
        reply.Push<u32>(u'y' | (u'!' << 16));
        for (int i = 0; i < 6; ++i) {
            reply.Push<u32>(0);
        }
        reply.Push<u32>(0);
    }

    // Inputs: unknown, the capacity of the list. Outputs: result, 0 friends; the list (zeros,
    // capacity * 16 bytes) as static buffer 0.
    void GetFriendKeyList(Request& request) {
        const u32 unknown = request.Pop<u32>();
        const u32 frd_count = request.Pop<u32>();
        MH4N_LOG(Warning, kLog, "(STUBBED) called, unknown={}, frd_count={}", unknown, frd_count);
        Reply& reply = request.MakeReply(2, 2);
        reply.Push(kResultSuccess);
        reply.Push<u32>(0);
        reply.PushStaticBuffer(Zeros(static_cast<u64>(kFriendKeySize) * frd_count), 0);
    }

    // Inputs: count, the friend keys (static buffer). Outputs: result; count * 8 bytes (zeros).
    void GetFriendProfile(Request& request) {
        const u32 count = request.Pop<u32>();
        CheckKeys(request, count);
        MH4N_LOG(Warning, kLog, "(STUBBED) called, count={}", count);
        Reply& reply = request.MakeReply(1, 2);
        reply.Push(kResultSuccess);
        reply.PushStaticBuffer(Zeros(static_cast<u64>(kProfileSize) * count), 0);
    }

    // Inputs: count, the friend keys (static buffer). Outputs: result; count bytes (zeros; Azahar
    // assumes one byte per friend).
    void GetFriendAttributeFlags(Request& request) {
        const u32 count = request.Pop<u32>();
        CheckKeys(request, count);
        MH4N_LOG(Warning, kLog, "(STUBBED) called, count={}", count);
        Reply& reply = request.MakeReply(1, 2);
        reply.Push(kResultSuccess);
        reply.PushStaticBuffer(Zeros(count), 0);
    }

    // Inputs: count, the scrambled codes (static buffer, 12 bytes each). Outputs: result; count * 8
    // bytes (zeros: Azahar does not unscramble anything).
    void UnscrambleLocalFriendCode(Request& request) {
        const u32 count = request.Pop<u32>();
        const StaticBuffer* codes = request.PopStaticBuffer();
        if (codes == nullptr ||
            codes->size != static_cast<u64>(count) * kScrambledFriendCodeSize) {
            MH4N_LOG(Error, kLog, "Wrong input buffer size");
        }
        MH4N_LOG(Warning, kLog, "(STUBBED) called");
        Reply& reply = request.MakeReply(1, 2);
        reply.Push(kResultSuccess);
        reply.PushStaticBuffer(Zeros(static_cast<u64>(kFriendCodeSize) * count), 0);
    }

    // Inputs: the SDK version, the calling PID. Outputs: result.
    void SetClientSdkVersion(Request& request) {
        const u32 version = request.Pop<u32>();
        request.PopPid();
        MH4N_LOG(Warning, kLog, "(STUBBED) called, version: 0x{:08X}", version);
        request.MakeReply(1, 0).Push(kResultSuccess);
    }

    // Outputs: the result of the last login or request (always success without --internet).
    void GetLastResponseResult(Request& request) {
        request.MakeReply(1, 0).Push(state_->last_response);
    }

    // ---- with --internet only ----

    static void ReplyStatic(Request& request, std::vector<u8> data) {
        Reply& reply = request.MakeReply(1, 2);
        reply.Push(kResultSuccess);
        reply.PushStaticBuffer(std::move(data), 0);
    }

    void Logout(Request& request) {
        state_->logged_in = false;
        request.MakeReply(1, 0).Push(kResultSuccess);
    }

    // Inputs: the size of the buffer. Outputs: result; the password and its NUL as static buffer 0.
    void GetMyPassword(Request& request) {
        std::vector<u8> buffer = Zeros(request.Pop<u32>());
        if (state_->identity) {
            const std::string& password = state_->identity->password;
            std::copy_n(password.begin(), std::min(password.size(), buffer.size()), buffer.begin());
        }
        ReplyStatic(request, std::move(buffer));
    }

    // Inputs: count, the friend keys. Outputs: result; count FriendPresence, zeros ("not found").
    void GetFriendPresence(Request& request) {
        ReplyStatic(request, Zeros(static_cast<u64>(kFriendPresenceSize) * request.Pop<u32>()));
    }

    // Inputs: two sizes, count, two flags, the friend keys. Outputs: result; count empty names.
    void GetFriendScreenName(Request& request) {
        request.Pop<u32>();
        request.Pop<u32>();
        ReplyStatic(request, Zeros(static_cast<u64>(kScreenNameSize) * request.Pop<u32>()));
    }

    void UpdateGameMode(Request& request) { request.MakeReply(1, 0).Push(kResultSuccess); }

    void AttachToEventNotification(Request& request) {
        state_->notification_event = request.PopObject<Event>();
        request.MakeReply(1, 0).Push(kResultSuccess);
    }

    // Inputs: the capacity of the list. Outputs: result, unknown, 0 events; the list (zeros) as static buffer 0.
    void GetEventNotification(Request& request) {
        const u32 capacity = request.Pop<u32>();
        Reply& reply = request.MakeReply(3, 2);
        reply.Push(kResultSuccess);
        reply.Push<u32>(0);
        reply.Push<u32>(0);
        reply.PushStaticBuffer(Zeros(static_cast<u64>(kNotificationEventSize) * capacity), 0);
    }

    // Inputs: a result. Outputs: result, the number the game shows for it (0 for another module's).
    void ResultToErrorCode(Request& request) {
        const Result result = request.Pop<u32>();
        Reply& reply = request.MakeReply(2, 0);
        reply.Push(kResultSuccess);
        reply.Push<u32>(ResultModule(result) == kModuleFrd ? kErrorCodeBase + ResultDescription(result) : 0);
    }

    // Inputs: the game server id, the in-game name (12 UTF-16 units), the SDK version (major, minor), the calling
    // PID, the event to signal when the account server has answered. Outputs: result (the request is accepted).
    void RequestGameAuthentication(Request& request) {
        frd::NascLogin login;
        login.game_server_id = request.Pop<u32>();
        for (int i = 0; i < 6; ++i) {
            const u32 units = request.Pop<u32>();
            login.in_game_name += static_cast<char16_t>(units);
            login.in_game_name += static_cast<char16_t>(units >> 16);
        }
        login.in_game_name.resize(std::min(login.in_game_name.find(u'\0'), login.in_game_name.size()));
        request.Pop<u32>();
        request.Pop<u32>();
        request.PopPid();
        std::shared_ptr<Event> event = request.PopObject<Event>();
        MH4N_LOG(Info, kLog, "called, game server id {:08X}", login.game_server_id);

        // The request this one replaces ends now; if the game waits on the same event, that is this one's.
        if (state_->pending_event && state_->pending_event != event) state_->pending_event->Signal();
        state_->pending_event = std::move(event);
        state_->authentication = {};
        auto answer = std::make_shared<NascAnswer>();
        const HttpsPost* post = Registry<HttpsPost>::Instance().Find("platform");
        if (state_->identity && post != nullptr) {
            login.title_id = state_->title_id;
            login.device_name = cfg::GetUserName(Context());
            login.device_time = DeviceTime();
            login.region = cfg::GetRegion(Context());
            login.language = cfg::GetSystemLanguage(Context());
            std::thread([answer, post = *post, https = frd::MakeLoginRequest(*state_->identity, login)] {
                answer->response = post(https);
                answer->done = true;
            }).detach();
        } else {
            MH4N_LOG(Error, kLog, "no online login: {}",
                     state_->identity ? "this build has no HTTPS" : "there is no online identity");
            answer->done = true;
        }
        state_->pending = answer;
        AwaitLogin(Context().GetKernel(), state_, answer);
        request.MakeReply(1, 0).Push(kResultSuccess);
    }

    // Outputs: result; the answer to the last RequestGameAuthentication as static buffer 0.
    void GetGameAuthenticationData(Request& request) {
        std::vector<u8> data(sizeof(state_->authentication));
        std::memcpy(data.data(), &state_->authentication, data.size());
        ReplyStatic(request, std::move(data));
    }

    // Inputs: the game server id, two texts (3 and 2 words), the SDK version, the calling PID, the event.
    // shortcut: always refused, ask NASC (its action SVCLOC) when the game's DLC menu must work online.
    void RequestServiceLocator(Request& request) {
        for (int i = 0; i < 8; ++i) request.Pop<u32>();
        request.PopPid();
        Refuse(request);
    }

    // Outputs: result; ServiceLocatorData: the NASC result, then zeros, as static buffer 0.
    void GetServiceLocatorData(Request& request) {
        std::vector<u8> data = Zeros(kServiceLocatorDataSize);
        std::memcpy(data.data(), &frd::kNascNoAnswer, sizeof(u32));
        ReplyStatic(request, std::move(data));
    }

    void GetMyApproachContext(Request& request) { ReplyStatic(request, Zeros(kApproachContextSize)); }

    // Inputs: a size, the event, two static buffers. A friend can't be added.
    void AddFriendWithApproach(Request& request) {
        request.Pop<u32>();
        Refuse(request);
    }

    // Accepts a request and says at once, through its event and GetLastResponseResult, that it failed.
    void Refuse(Request& request) {
        const std::shared_ptr<Event> event = request.PopObject<Event>();
        state_->last_response = NascError(frd::kNascNoAnswer);
        if (event) event->Signal();
        request.MakeReply(1, 0).Push(kResultSuccess);
    }

    static void CheckKeys(Request& request, u32 count) {
        const StaticBuffer* keys = request.PopStaticBuffer();
        if (keys == nullptr || keys->size != static_cast<u64>(count) * kFriendKeySize) {
            MH4N_LOG(Error, kLog, "friend key list size does not match the count {}", count);
        }
    }

    std::shared_ptr<FrdState> state_;
};

MH4N_REGISTER(ServiceFactory, "frd:u",
              ServiceFactory([](ServiceContext& context) { return std::make_unique<FrdU>(context); },
                             8));

// Before the game starts, so a wrong identity is told at once and not when the player goes online.
void LoadIdentity(Runtime& rt) {
    ServiceManager* manager = FindServiceManager(rt);
    if (manager == nullptr || !rt.GetOptions().Has("--internet")) return;
    const std::shared_ptr<FrdState> state = manager->Context().State<FrdState>("frd:u");
    state->internet = true;
    if (rt.GetLoader() != nullptr) state->title_id = rt.GetLoader()->Image().program_id;
    std::string error = "there is no user folder";
    if (!rt.UserFolder().empty()) {
        state->identity = frd::LoadOnlineIdentity(
            utf8::PathToUtf8(utf8::PathFromUtf8(rt.UserFolder()) / "online"), &error);
    }
    if (state->identity) {
        MH4N_LOG(Info, kLog, "online play: the console's identity is loaded");
    } else {
        MH4N_LOG(Warning, kLog, "online play is off: {} (the folder \"online\" of the user folder)", error);
    }
}

MH4N_REGISTER(BootStep, "services.ipc.frd", BootStep{Phase::Services, LoadIdentity});

}  // namespace

}  // namespace mh4n
