#include <Windows.h>
#include <d3d9.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <cfloat>
#include <algorithm>
#include <mutex>
#include <string>
#include <array>
#include <vector>
#include <unordered_map>

#include <MinHook.h>
#include "RakHook/rakhook.hpp"
#include "RakHook/wrappers/minhook.hpp"
#include "RakNet/BitStream.h"

#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

using rh = rakhook::hooker<rakhook::wrappers::minhook>;

// -------------------------------------------------------------------------
// Protocol Constants (ตรงกับ modules/inventory.inc ฝั่ง Pawn)
// -------------------------------------------------------------------------
static constexpr uint8_t VF_INV_PACKET_ID    = 220;
static constexpr uint8_t VF_SPEEDO_PACKET_ID = 221;
static constexpr uint8_t VF_SHOP_PACKET_ID   = 222;
static constexpr uint8_t VF_AUTH_PACKET_ID   = 223;
static constexpr uint8_t VF_HUD_PACKET_ID    = 224;
static constexpr uint8_t VF_ATM_PACKET_ID    = 225;
static constexpr uint8_t VF_PROMPT_PACKET_ID = 226;
static constexpr uint8_t VF_GARAGE_PACKET_ID = 227;
static constexpr uint8_t VF_DEALER_PACKET_ID = 228;
static constexpr uint8_t VF_NOTIFY_PACKET_ID = 229;
static constexpr uint8_t VF_GACHA_PACKET_ID   = 230;
static constexpr uint8_t VF_FACTION_PACKET_ID = 231;
static constexpr uint8_t VF_JOB_PACKET_ID     = 232;
static constexpr uint8_t VF_DEATH_PACKET_ID   = 233;

static constexpr uint8_t DEATH_S2C_STATE      = 1;
static constexpr uint8_t DEATH_C2S_CALL_MEDIC = 1;
static constexpr uint8_t DEATH_C2S_RESPAWN    = 2;

static constexpr uint8_t JOB_S2C_START        = 1;
static constexpr uint8_t JOB_S2C_STOP         = 2;
static constexpr uint8_t JOB_S2C_COMPLETE     = 3;
static constexpr uint8_t JOB_C2S_START        = 1;
static constexpr uint8_t JOB_C2S_CANCEL       = 2;

static constexpr uint8_t FACTION_S2C_OPEN     = 1;
static constexpr uint8_t FACTION_S2C_SEARCH   = 2;
static constexpr uint8_t FACTION_S2C_CLOSE    = 3;
static constexpr uint8_t FACTION_C2S_REQ_OPEN = 1;
static constexpr uint8_t FACTION_C2S_ACTION   = 2;
static constexpr uint8_t FACTION_C2S_CLOSE    = 3;

static constexpr uint8_t GACHA_S2C_OPEN      = 1;
static constexpr uint8_t GACHA_S2C_RESULT    = 2;
static constexpr uint8_t GACHA_S2C_CLOSE     = 3;
static constexpr uint8_t GACHA_C2S_REQ_OPEN  = 1;
static constexpr uint8_t GACHA_C2S_SPIN      = 2;
static constexpr uint8_t GACHA_C2S_CLOSE     = 3;

static constexpr uint8_t DEALER_S2C_OPEN     = 1;
static constexpr uint8_t DEALER_S2C_CLOSE    = 2;
static constexpr uint8_t DEALER_C2S_REQ_OPEN = 1;
static constexpr uint8_t DEALER_C2S_BUY      = 2;
static constexpr uint8_t DEALER_C2S_CLOSE    = 3;

static constexpr uint8_t GARAGE_S2C_OPEN     = 1;
static constexpr uint8_t GARAGE_S2C_CLOSE    = 2;
static constexpr uint8_t GARAGE_C2S_REQ_OPEN = 1;
static constexpr uint8_t GARAGE_C2S_PREVIEW  = 2;
static constexpr uint8_t GARAGE_C2S_WITHDRAW = 3;
static constexpr uint8_t GARAGE_C2S_CLOSE    = 4;

static constexpr uint8_t ATM_S2C_OPEN     = 1;
static constexpr uint8_t ATM_S2C_SYNC     = 2;
static constexpr uint8_t ATM_S2C_CLOSE    = 3;
static constexpr uint8_t ATM_C2S_DEPOSIT  = 1;
static constexpr uint8_t ATM_C2S_WITHDRAW = 2;
static constexpr uint8_t ATM_C2S_TRANSFER = 3;
static constexpr uint8_t ATM_C2S_CLOSE    = 4;
static constexpr uint8_t ATM_C2S_REQ_OPEN = 5;

static constexpr uint8_t AUTH_S2C_OPEN     = 1;
static constexpr uint8_t AUTH_S2C_CLOSE    = 2;
static constexpr uint8_t AUTH_C2S_LOGIN    = 1;
static constexpr uint8_t AUTH_C2S_REGISTER = 2;
static constexpr uint8_t AUTH_C2S_QUIT     = 3;

static constexpr uint8_t SHOP_S2C_OPEN  = 1;
static constexpr uint8_t SHOP_S2C_CASH  = 2;
static constexpr uint8_t SHOP_S2C_CLOSE = 3;
static constexpr uint8_t SHOP_C2S_BUY      = 1;
static constexpr uint8_t SHOP_C2S_CLOSE    = 2;
static constexpr uint8_t SHOP_C2S_REQ_OPEN = 3;
static constexpr uint8_t INV_S2C_OPEN     = 1;
static constexpr uint8_t INV_S2C_SYNC     = 2;
static constexpr uint8_t INV_S2C_CLOSE    = 3;
static constexpr uint8_t INV_S2C_ACK      = 4;
static constexpr uint8_t INV_S2C_ITEMS    = 5;

static constexpr uint8_t INV_C2S_HELLO      = 1;
static constexpr uint8_t INV_C2S_REQ_TOGGLE = 2;
static constexpr uint8_t INV_C2S_MOVE_SLOT  = 3;
static constexpr uint8_t INV_C2S_USE_SLOT   = 4;
static constexpr uint8_t INV_C2S_DROP_SLOT  = 5;
static constexpr uint8_t INV_C2S_CLOSE      = 6;
static constexpr uint8_t INV_C2S_GIVE_SLOT  = 7;

static constexpr int MAX_INV_SLOTS    = 36;
static constexpr int INV_HOTBAR_SLOTS = 6;

// -------------------------------------------------------------------------
// Dynamic Item Registry (รับรายชื่อ + รูป PNG จากเซิร์ฟเวอร์อัตโนมัติ)
// -------------------------------------------------------------------------
struct ItemMeta {
    std::string name;
    std::string desc;
    std::string iconFile;
};

struct InvSlot {
    uint16_t itemId = 0;
    int32_t  amount = 0;
};

struct SpeedoState {
    bool        active    = false;
    uint16_t    speed     = 0;
    uint8_t     gear      = 0;
    uint16_t    rpm       = 850;
    uint8_t     fuel      = 100;
    uint8_t     healthPct = 100;
    uint8_t     flags     = 0; // bit0=engine, bit1=locked, bit2=lights
    std::string vehName   = "Vehicle";
};

struct ShopItemEntry {
    uint16_t itemId = 0;
    int32_t  price  = 0;
};

struct ShopState {
    uint16_t    shopId     = 0;
    int32_t     playerCash = 0;
    std::string shopName   = "Vanfesta Shop";
    std::vector<ShopItemEntry> items;
};

struct AuthState {
    uint8_t     mode = 1; // 1 = Login, 0 = Register
    std::string username;
    std::string errMsg;
};

// -------------------------------------------------------------------------
// Global State
// -------------------------------------------------------------------------
static HMODULE g_hModule = nullptr;
static HWND    g_hWnd    = nullptr;
static WNDPROC g_OrigWndProc = nullptr;
static IDirect3DDevice9* g_pDevice = nullptr;

static bool g_ImGuiReady   = false;
static bool g_RakHookReady = false;
static bool g_ServerAck    = false;
static ULONGLONG g_LastHelloTick = 0;
static bool g_InvOpen        = false;
static bool g_PrevInvOpen    = false;
static bool g_NeedEmptyFrame = false;
static int  g_SelSlot        = -1;
static int  g_BagSessionId   = 1;
static float g_OpenAnim      = 0.0f;
static std::array<float, MAX_INV_SLOTS> g_SlotHoverAnim{};
static char g_SearchBuf[64]  = "";

static std::mutex g_InvMutex;
static std::array<InvSlot, MAX_INV_SLOTS> g_Slots{};
static std::unordered_map<uint16_t, ItemMeta> g_ItemRegistry = {
    { 1, { "เบอร์เกอร์", "ฟื้นฟูอาหาร +35% และเลือด +10",  "burger.png" } },
    { 2, { "น้ำดื่ม",    "ฟื้นฟูค่าน้ำ +40%",               "water.png"  } },
    { 3, { "เงินสด",     "กดใช้เพื่อนำเงินเข้ากระเป๋าตังค์", "money.png"  } },
};
static std::unordered_map<std::string, IDirect3DTexture9*> g_IconCache;
static IDirect3DTexture9* g_MainBgTexture = nullptr;
static IDirect3DTexture9* g_SpeedoBgTexture = nullptr;
static IDirect3DTexture9* g_ShopBgTexture = nullptr;
static IDirect3DTexture9* g_AuthBgTexture = nullptr;
static IDirect3DTexture9* g_AtmBgTexture  = nullptr;
static IDirect3DTexture9* g_GarageBgTexture = nullptr;
static IDirect3DTexture9* g_DealerBgTexture = nullptr;
static IDirect3DTexture9* g_GachaBgTexture  = nullptr;
static IDirect3DTexture9* g_FactionBgTexture = nullptr;
static IDirect3DTexture9* g_HudBgTexture       = nullptr;
static IDirect3DTexture9* g_HudFoodIconTex     = nullptr;
static IDirect3DTexture9* g_HudWaterIconTex    = nullptr;
static IDirect3DTexture9* g_RadarMapTexture    = nullptr;
static IDirect3DTexture9* g_JobBgTexture       = nullptr;
static IDirect3DTexture9* g_JobLogoTexture     = nullptr;
static ImFont* g_BigFont = nullptr;

struct HudState {
    bool    active = false;
    uint8_t hp     = 100;
    uint8_t armour = 0;
    uint8_t food   = 100;
    uint8_t water  = 100;
};
static HudState g_Hud{};
static float g_HudAlpha       = 0.0f;
static float g_HudSmoothHp    = 100.0f;
static float g_HudSmoothArm   = 0.0f;
static float g_HudSmoothFood  = 100.0f;
static float g_HudSmoothWater = 100.0f;

static SpeedoState g_Speedo{};
static float g_SpeedoAlpha = 0.0f;
static float g_SmoothSpeed = 0.0f;
static float g_SmoothRpm   = 850.0f;
static float g_SmoothFuel  = 100.0f;
static float g_SmoothHp    = 100.0f;

static bool  g_ShopOpen      = false;
static bool  g_PrevShopOpen  = false;
static ShopState g_Shop{};
static int   g_ShopSelIdx    = -1;
static int   g_ShopBuyQty    = 1;
static int   g_ShopSessionId = 1;
static float g_ShopAnim      = 0.0f;
static char  g_ShopSearchBuf[64] = "";

static bool  g_AuthOpen      = false;
static bool  g_PrevAuthOpen  = false;
static AuthState g_Auth{};
static char  g_AuthPassBuf[64]  = "";
static char  g_AuthPass2Buf[64] = "";
static char  g_AuthLocalErr[128] = "";
static int   g_AuthGender    = 1;
static int   g_AuthSessionId = 1;
static float g_AuthAnim      = 0.0f;

struct AtmState {
    int32_t     cash     = 0;
    int32_t     bank     = 0;
    std::string username = "Player";
    bool        statusOk = true;
    std::string statusMsg;
};
static bool  g_AtmOpen      = false;
static bool  g_PrevAtmOpen  = false;
static AtmState g_Atm{};
static int   g_AtmTab       = 0; // 0=Deposit, 1=Withdraw, 2=Transfer
static char  g_AtmAmtBuf[32]    = "";
static char  g_AtmTargetBuf[16] = "";
static int   g_AtmSessionId = 1;
static float g_AtmAnim      = 0.0f;

struct PromptState {
    bool        active = false;
    float       wx     = 0.0f;
    float       wy     = 0.0f;
    float       wz     = 0.0f;
    std::string key    = "E";
    std::string title  = "";
    std::string hint   = "";
};
static PromptState g_Prompt{};
static float g_PromptAlpha = 0.0f;

struct GarageVehEntry {
    int32_t     vehDbId = 0;
    uint16_t    model   = 400;
    uint8_t     stored  = 1;
    uint8_t     fuel    = 100;
    uint8_t     hpPct   = 100;
    std::string plate;
};
struct GarageState {
    std::string garageName = "Vanfesta Garage";
    std::vector<GarageVehEntry> vehicles;
};
static bool        g_GarageOpen      = false;
static bool        g_PrevGarageOpen  = false;
static GarageState g_Garage{};
static int         g_GarageSelIdx    = -1;
static int         g_GarageSessionId = 1;
static float       g_GarageAnim      = 0.0f;

struct DealerVehEntry {
    uint16_t model = 400;
    int32_t  price = 0;
};
struct DealerState {
    int32_t     dealerId   = 0;
    int32_t     playerCash = 0;
    std::string dealerName = "Vanfesta Motors";
    std::vector<DealerVehEntry> vehicles;
};
static bool        g_DealerOpen      = false;
static DealerState g_Dealer{};
static int         g_DealerSelIdx    = -1;
static int         g_DealerColorIdx  = 0;
static int         g_DealerSessionId = 1;
static float       g_DealerAnim      = 0.0f;

struct NotifyToast {
    uint8_t     type       = 0; // 0=INFO, 1=OK, 2=ERR, 3=WARN
    float       duration   = 4.2f;
    float       age        = 0.0f;
    std::string tag;
    std::string msg;
};
static std::vector<NotifyToast> g_NotifyToasts;

struct GachaPrizeEntry {
    uint8_t     type    = 0;
    int32_t     val     = 0;
    int32_t     qty     = 1;
    uint8_t     rarity  = 0;
    uint16_t    pct10   = 0;
    std::string label;
    std::string iconFile;
};
struct GachaParticle {
    float x = 0.0f, y = 0.0f;
    float vx = 0.0f, vy = 0.0f;
    float life = 0.0f, maxLife = 1.0f;
    float size = 3.0f;
    uint8_t rarity = 0;
};
struct GachaState {
    int32_t     gachaId      = 0;
    int32_t     costCash     = 0;
    int32_t     ticketItemId = 0;
    int32_t     playerCash   = 0;
    int32_t     playerTickets = 0;
    std::string gachaName    = "Vanfesta Gacha";
    std::vector<GachaPrizeEntry> prizes;
};
static bool        g_GachaOpen      = false;
static GachaState  g_Gacha{};
static int         g_GachaSessionId = 1;
static float       g_GachaAnim      = 0.0f;
static bool        g_GachaSpinning  = false;
static bool        g_GachaWaiting   = false;
static float       g_GachaSpinTime  = 0.0f;
static const float GACHA_SPIN_DUR   = 4.0f;
static int         g_GachaWinIdx    = 0;
static std::vector<int> g_GachaReel;
static std::string g_GachaResultMsg;
static float       g_GachaFxTimer   = -1.0f;
static std::vector<GachaParticle> g_GachaParticles;

struct FactNearEntry {
    int32_t     id     = -1;
    float       dist   = 0.0f;
    uint8_t     cuffed = 0;
    std::string name;
};
struct FactMemberEntry {
    int32_t     id   = -1;
    uint8_t     rank = 1;
    std::string name;
};
struct FactSearchEntry {
    uint8_t     slot   = 0;
    uint16_t    itemId = 0;
    int32_t     amt    = 0;
    std::string name;
};
struct FactionState {
    int32_t     factionId  = 0;
    uint8_t     type       = 0; // 1=Police, 2=Medic, 3=Mech, 4=Council, 5=Gang
    uint8_t     myRank     = 0;
    int32_t     color      = -1;
    int32_t     maxMembers = 15;
    std::string name;
    std::vector<FactNearEntry>   nearby;
    std::vector<FactMemberEntry> members;
    int32_t     searchTargetId = -1;
    std::string searchTargetName;
    std::vector<FactSearchEntry> searchItems;
};
static bool         g_FactionOpen      = false;
static FactionState g_Faction{};
static int          g_FactionLeftTab   = 0; // 0=Nearby, 1=Members
static int32_t      g_FactionSelTarget = -1;
static int          g_FactionSessionId = 1;
static float        g_FactionAnim      = 0.0f;
static char         g_FactJailMinBuf[16]  = "5";
static char         g_FactJailReason[96]  = "";
static char         g_FactGovBuf[96]      = "";
static int          g_FactPoliceTab       = 0; // 0=Control/Search, 1=AutoCharge/Jail
static int          g_CrimeCement         = 0;
static int          g_CrimeWire           = 0;
static int          g_CrimeWeed           = 0;
static int          g_CrimeExtraMin       = 0;
static int          g_CrimeBailMin        = 0;

struct JobParticle
{
    float x, y, vx, vy, life, maxLife, size;
    ImU32 col;
};

static bool         g_JobWorking          = false;
static uint32_t     g_JobStartMs          = 0;
static uint32_t     g_JobDurMs            = 10000;
static uint8_t      g_JobMode             = 0; // 0=gather, 1=process
static std::string  g_JobTitle            = "";
static uint32_t     g_JobCompleteFlashEnd = 0;
static std::string  g_JobCompleteMsg      = "";
static std::vector<JobParticle> g_JobParticles;

static bool         g_DeadActive          = false;
static uint32_t     g_DeadEndTick         = 0;
static bool         g_DeadHasMedic        = false;
static bool         g_DeadCalledMedic     = false;

static bool IsAnyUiOpen() { return g_InvOpen || g_ShopOpen || g_AuthOpen || g_AtmOpen || g_GarageOpen || g_DealerOpen || g_GachaOpen || g_FactionOpen; }

// Hook Typedefs
using EndScene_t       = HRESULT(APIENTRY*)(IDirect3DDevice9*);
using Present_t        = HRESULT(APIENTRY*)(IDirect3DDevice9*, CONST RECT*, CONST RECT*, HWND, CONST RGNDATA*);
using Reset_t          = HRESULT(APIENTRY*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using SetCursorPos_t   = BOOL(WINAPI*)(int, int);
using GetDeviceState_t = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8A*, DWORD, LPVOID);

static EndScene_t       g_OrigEndScene       = nullptr;
static Present_t        g_OrigPresent        = nullptr;
static Reset_t          g_OrigReset          = nullptr;
static SetCursorPos_t   g_OrigSetCursorPos   = nullptr;
static GetDeviceState_t g_OrigGetDeviceState = nullptr;
static bool             g_RenderedThisFrame  = false;

static void LogMsg(const char* fmt, ...)
{
    FILE* f = fopen("VanfestaInv.log", "a");
    if (!f) return;
    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fprintf(f, "\n");
    fclose(f);
}

// -------------------------------------------------------------------------
// Helpers
// -------------------------------------------------------------------------
static void SendInvPacket(uint8_t subId, int arg1 = -1, int arg2 = -1)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_INV_PACKET_ID);
    bs.Write(subId);
    if (arg1 >= 0) bs.Write(static_cast<uint8_t>(arg1));
    if (arg2 >= 0) bs.Write(static_cast<uint8_t>(arg2));
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendShopBuy(uint16_t shopId, uint16_t itemId, uint16_t qty)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_SHOP_PACKET_ID);
    bs.Write(SHOP_C2S_BUY);
    bs.Write(shopId);
    bs.Write(itemId);
    bs.Write(qty);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendShopClose()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_SHOP_PACKET_ID);
    bs.Write(SHOP_C2S_CLOSE);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendShopReqOpen()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_SHOP_PACKET_ID);
    bs.Write(SHOP_C2S_REQ_OPEN);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAuthLogin(const char* pass)
{
    if (!g_RakHookReady) return;
    uint8_t len = static_cast<uint8_t>((std::min)(strlen(pass), size_t(63)));
    RakNet::BitStream bs;
    bs.Write(VF_AUTH_PACKET_ID);
    bs.Write(AUTH_C2S_LOGIN);
    bs.Write(len);
    if (len > 0) bs.Write(pass, len);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAuthRegister(uint8_t gender, const char* pass)
{
    if (!g_RakHookReady) return;
    uint8_t len = static_cast<uint8_t>((std::min)(strlen(pass), size_t(63)));
    RakNet::BitStream bs;
    bs.Write(VF_AUTH_PACKET_ID);
    bs.Write(AUTH_C2S_REGISTER);
    bs.Write(gender);
    bs.Write(len);
    if (len > 0) bs.Write(pass, len);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAuthQuit()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_AUTH_PACKET_ID);
    bs.Write(AUTH_C2S_QUIT);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAtmDeposit(int32_t amt)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_ATM_PACKET_ID);
    bs.Write(ATM_C2S_DEPOSIT);
    bs.Write(amt);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAtmWithdraw(int32_t amt)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_ATM_PACKET_ID);
    bs.Write(ATM_C2S_WITHDRAW);
    bs.Write(amt);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAtmTransfer(int32_t targetId, int32_t amt)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_ATM_PACKET_ID);
    bs.Write(ATM_C2S_TRANSFER);
    bs.Write(targetId);
    bs.Write(amt);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAtmClose()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_ATM_PACKET_ID);
    bs.Write(ATM_C2S_CLOSE);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendAtmReqOpen()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_ATM_PACKET_ID);
    bs.Write(ATM_C2S_REQ_OPEN);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendGarageReqOpen()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_GARAGE_PACKET_ID);
    bs.Write(GARAGE_C2S_REQ_OPEN);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendGaragePreview(int32_t vehDbId)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_GARAGE_PACKET_ID);
    bs.Write(GARAGE_C2S_PREVIEW);
    bs.Write(vehDbId);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendGarageWithdraw(int32_t vehDbId)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_GARAGE_PACKET_ID);
    bs.Write(GARAGE_C2S_WITHDRAW);
    bs.Write(vehDbId);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendGarageClose()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_GARAGE_PACKET_ID);
    bs.Write(GARAGE_C2S_CLOSE);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendDealerReqOpen()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_DEALER_PACKET_ID);
    bs.Write(DEALER_C2S_REQ_OPEN);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendDealerBuy(int32_t dealerId, uint16_t model, uint8_t c1, uint8_t c2)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_DEALER_PACKET_ID);
    bs.Write(DEALER_C2S_BUY);
    bs.Write(dealerId);
    bs.Write(model);
    bs.Write(c1);
    bs.Write(c2);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendDealerClose()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_DEALER_PACKET_ID);
    bs.Write(DEALER_C2S_CLOSE);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendGachaReqOpen()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_GACHA_PACKET_ID);
    bs.Write(GACHA_C2S_REQ_OPEN);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendGachaSpin(int32_t gachaId, uint8_t useTicket)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_GACHA_PACKET_ID);
    bs.Write(GACHA_C2S_SPIN);
    bs.Write(gachaId);
    bs.Write(useTicket);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendGachaClose()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_GACHA_PACKET_ID);
    bs.Write(GACHA_C2S_CLOSE);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendFactionReqOpen()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_FACTION_PACKET_ID);
    bs.Write(FACTION_C2S_REQ_OPEN);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendFactionAction(uint8_t actId, int32_t targetId, int32_t arg1 = 0, const char* text = "", int32_t arg2 = 0)
{
    if (!g_RakHookReady) return;
    uint8_t len = static_cast<uint8_t>((std::min)(strlen(text), size_t(95)));
    RakNet::BitStream bs;
    bs.Write(VF_FACTION_PACKET_ID);
    bs.Write(FACTION_C2S_ACTION);
    bs.Write(actId);
    bs.Write(targetId);
    bs.Write(arg1);
    bs.Write(arg2);
    bs.Write(len);
    if (len > 0) bs.Write(text, len);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendFactionClose()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_FACTION_PACKET_ID);
    bs.Write(FACTION_C2S_CLOSE);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendJobStart()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_JOB_PACKET_ID);
    bs.Write(JOB_C2S_START);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendJobCancel()
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_JOB_PACKET_ID);
    bs.Write(JOB_C2S_CANCEL);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static void SendDeathAction(uint8_t subId)
{
    if (!g_RakHookReady) return;
    RakNet::BitStream bs;
    bs.Write(VF_DEATH_PACKET_ID);
    bs.Write(subId);
    rh::send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

static bool IsSampTyping()
{
    uintptr_t sampBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("samp.dll"));
    if (!sampBase) return false;
    uintptr_t pInput = *reinterpret_cast<uintptr_t*>(sampBase + 0x2ACA14);
    if (pInput && *reinterpret_cast<int*>(pInput + 0x14E0) != 0) return true;
    uintptr_t pDialog = *reinterpret_cast<uintptr_t*>(sampBase + 0x2AC9E0);
    if (pDialog && *reinterpret_cast<int*>(pDialog + 0x28) != 0) return true;
    return false;
}

static IDirect3DTexture9* LoadPngTexture(IDirect3DDevice9* device, const char* path)
{
    if (!device || !path || !path[0]) return nullptr;

    int w = 0, h = 0, channels = 0;
    unsigned char* rgba = stbi_load(path, &w, &h, &channels, 4);
    if (!rgba) return nullptr;

    IDirect3DTexture9* tex = nullptr;
    if (FAILED(device->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr)) || !tex)
    {
        stbi_image_free(rgba);
        return nullptr;
    }

    D3DLOCKED_RECT rect{};
    if (SUCCEEDED(tex->LockRect(0, &rect, nullptr, 0)))
    {
        for (int y = 0; y < h; ++y)
        {
            uint8_t* dst = static_cast<uint8_t*>(rect.pBits) + y * rect.Pitch;
            const uint8_t* src = rgba + y * w * 4;
            for (int x = 0; x < w; ++x)
            {
                dst[x * 4 + 0] = src[x * 4 + 2]; // B
                dst[x * 4 + 1] = src[x * 4 + 1]; // G
                dst[x * 4 + 2] = src[x * 4 + 0]; // R
                dst[x * 4 + 3] = src[x * 4 + 3]; // A
            }
        }
        tex->UnlockRect(0);
    }

    stbi_image_free(rgba);
    return tex;
}

static ItemMeta GetItemMeta(uint16_t itemId)
{
    std::lock_guard<std::mutex> lk(g_InvMutex);
    auto it = g_ItemRegistry.find(itemId);
    if (it != g_ItemRegistry.end()) return it->second;
    return { "ไอเท็ม #" + std::to_string(itemId), "", "" };
}

static IDirect3DTexture9* GetOrLoadIcon(const std::string& iconFile)
{
    if (iconFile.empty() || !g_pDevice) return nullptr;
    auto it = g_IconCache.find(iconFile);
    if (it != g_IconCache.end()) return it->second;

    std::string fullPath = (iconFile.find('\\') == std::string::npos && iconFile.find('/') == std::string::npos)
        ? ("VanfestaInv\\icons\\" + iconFile)
        : iconFile;
    IDirect3DTexture9* tex = LoadPngTexture(g_pDevice, fullPath.c_str());
    g_IconCache[iconFile] = tex;
    return tex;
}

static void LoadAllIcons(IDirect3DDevice9* device)
{
    if (!g_MainBgTexture)
    {
        g_MainBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\main.png");
    }
    if (!g_SpeedoBgTexture)
    {
        g_SpeedoBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\speedo_bg.png");
    }
    if (!g_ShopBgTexture)
    {
        g_ShopBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\shop_bg.png");
    }
    if (!g_AuthBgTexture)
    {
        g_AuthBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\auth_bg.png");
    }
    if (!g_AtmBgTexture)
    {
        g_AtmBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\atm_bg.png");
    }
    if (!g_GarageBgTexture)
    {
        g_GarageBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\garage_bg.png");
    }
    if (!g_DealerBgTexture)
    {
        g_DealerBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\dealership_bg.png");
    }
    if (!g_GachaBgTexture)
    {
        g_GachaBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\gacha_bg.png");
    }
    if (!g_FactionBgTexture)
    {
        g_FactionBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\faction_bg.png");
    }
    if (!g_HudBgTexture)
    {
        g_HudBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\hud_bg.png");
    }
    if (!g_RadarMapTexture)
    {
        g_RadarMapTexture = LoadPngTexture(device, "VanfestaInv\\icons\\radar_map.png");
    }
    if (!g_HudFoodIconTex)
    {
        g_HudFoodIconTex = LoadPngTexture(device, "VanfestaInv\\icons\\hud_icon_food.png");
    }
    if (!g_HudWaterIconTex)
    {
        g_HudWaterIconTex = LoadPngTexture(device, "VanfestaInv\\icons\\hud_icon_water.png");
    }
    if (!g_JobBgTexture)
    {
        g_JobBgTexture = LoadPngTexture(device, "VanfestaInv\\icons\\job_bg.png");
    }
    if (!g_JobLogoTexture)
    {
        g_JobLogoTexture = LoadPngTexture(device, "VanfestaInv\\icons\\job_logo.png");
    }
}

static void ApplyVanfestaStyle()
{
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 12.0f;
    s.ChildRounding     = 10.0f;
    s.FrameRounding     = 8.0f;
    s.PopupRounding     = 8.0f;
    s.GrabRounding      = 6.0f;
    s.WindowBorderSize  = 1.2f;
    s.FrameBorderSize   = 1.0f;
    s.WindowPadding     = ImVec2(16.0f, 14.0f);
    s.ItemSpacing       = ImVec2(8.0f, 8.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.055f, 0.086f, 0.106f, 0.95f); // #0E161B
    c[ImGuiCol_ChildBg]          = ImVec4(0.082f, 0.125f, 0.153f, 0.90f); // #152027
    c[ImGuiCol_Border]           = ImVec4(0.204f, 0.827f, 0.600f, 0.35f); // Emerald border
    c[ImGuiCol_TitleBg]          = ImVec4(0.055f, 0.086f, 0.106f, 1.00f);
    c[ImGuiCol_TitleBgActive]    = ImVec4(0.075f, 0.130f, 0.150f, 1.00f);
    c[ImGuiCol_Text]             = ImVec4(0.941f, 0.961f, 0.976f, 1.00f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.580f, 0.639f, 0.722f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.118f, 0.176f, 0.216f, 1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.165f, 0.255f, 0.306f, 1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.204f, 0.827f, 0.600f, 0.45f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.094f, 0.141f, 0.173f, 1.00f);
    c[ImGuiCol_DragDropTarget]   = ImVec4(0.204f, 0.827f, 0.600f, 1.00f);
}

static void GetSlotNormRect(int slot, float& nx, float& ny, float& nw, float& nh)
{
    if (slot < INV_HOTBAR_SLOTS)
    {
        // พิกัดจริงจาก main.png (2048x2048)
        nx = 227.0f / 2048.0f;
        ny = (745.0f + static_cast<float>(slot) * 182.0f) / 2048.0f;
        nw = 170.0f / 2048.0f;
        nh = 171.0f / 2048.0f;
    }
    else
    {
        int idx = slot - INV_HOTBAR_SLOTS;
        int col = idx % 6;
        int row = idx / 6;
        nx = (529.0f + static_cast<float>(col) * 210.0f) / 2048.0f;
        ny = (733.0f + static_cast<float>(row) * 241.0f) / 2048.0f;
        nw = 191.0f / 2048.0f;
        nh = 221.0f / 2048.0f;
    }
}

static void DrawSlot(int slotIdx, const ImVec2& p0, const ImVec2& size)
{
    InvSlot slot{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        slot = g_Slots[slotIdx];
    }

    const bool hasItem = (slot.itemId > 0 && slot.amount > 0);
    const bool isSelected = (g_SelSlot == slotIdx);
    const ItemMeta meta = hasItem ? GetItemMeta(slot.itemId) : ItemMeta{};
    IDirect3DTexture9* iconTex = hasItem ? GetOrLoadIcon(meta.iconFile) : nullptr;

    // ตรวจสอบการค้นหา (รองรับภาษาไทย UTF-8 + อังกฤษไม่สนตัวพิมพ์เล็กใหญ่)
    bool searchActive = (g_SearchBuf[0] != '\0');
    bool searchMatch = true;
    if (searchActive)
    {
        if (!hasItem)
        {
            searchMatch = false;
        }
        else
        {
            auto toLowerStr = [](std::string s) {
                for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                return s;
            };
            std::string q = toLowerStr(g_SearchBuf);
            std::string nm = toLowerStr(meta.name);
            std::string ds = toLowerStr(meta.desc);
            searchMatch = (nm.find(q) != std::string::npos || ds.find(q) != std::string::npos);
        }
    }

    ImGui::PushID(slotIdx);
    ImGui::SetCursorScreenPos(p0);

    ImVec2 p1 = ImVec2(p0.x + size.x, p0.y + size.y);
    ImGui::InvisibleButton("##slot", size);
    const bool hovered = ImGui::IsItemHovered();

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        g_SelSlot = slotIdx;
        LogMsg("[UI] LeftClick slot=%d item=%d amt=%d", slotIdx, slot.itemId, slot.amount);
    }
    if (hasItem && hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        LogMsg("[UI] DoubleClick USE slot=%d", slotIdx);
        g_InvOpen = false;
        SendInvPacket(INV_C2S_USE_SLOT, slotIdx);
        SendInvPacket(INV_C2S_CLOSE);
    }

    // คลิกขวาเปิดเมนูใช้งาน/ส่ง/ทิ้ง
    if (hasItem && ImGui::BeginPopupContextItem("##ctx"))
    {
        g_SelSlot = slotIdx;
        ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "%s (x%d)", meta.name.c_str(), slot.amount);
        ImGui::Separator();
        if (ImGui::MenuItem("ใช้งานไอเท็ม"))
        {
            LogMsg("[UI] CtxMenu USE slot=%d", slotIdx);
            g_InvOpen = false;
            ImGui::CloseCurrentPopup();
            SendInvPacket(INV_C2S_USE_SLOT, slotIdx);
            SendInvPacket(INV_C2S_CLOSE);
        }
        if (ImGui::MenuItem("ส่งให้ผู้เล่นอื่น"))
        {
            LogMsg("[UI] CtxMenu GIVE slot=%d", slotIdx);
            g_InvOpen = false;
            ImGui::CloseCurrentPopup();
            SendInvPacket(INV_C2S_GIVE_SLOT, slotIdx);
        }
        if (ImGui::MenuItem("ทิ้ง 1 ชิ้น"))
        {
            LogMsg("[UI] CtxMenu DROP slot=%d", slotIdx);
            g_InvOpen = false;
            ImGui::CloseCurrentPopup();
            SendInvPacket(INV_C2S_DROP_SLOT, slotIdx);
            SendInvPacket(INV_C2S_CLOSE);
        }
        ImGui::EndPopup();
    }

    // Drag Source
    if (hasItem && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
    {
        ImGui::SetDragDropPayload("VF_INV_SLOT", &slotIdx, sizeof(int));
        if (iconTex)
        {
            ImGui::Image((ImTextureID)(intptr_t)iconTex, ImVec2(40, 40));
            ImGui::SameLine();
        }
        ImGui::Text("%s x%d", meta.name.c_str(), slot.amount);
        ImGui::EndDragDropSource();
    }

    // Drop Target
    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("VF_INV_SLOT"))
        {
            int fromSlot = *static_cast<const int*>(payload->Data);
            if (fromSlot != slotIdx && fromSlot >= 0 && fromSlot < MAX_INV_SLOTS)
            {
                SendInvPacket(INV_C2S_MOVE_SLOT, fromSlot, slotIdx);
                g_SelSlot = slotIdx;
            }
        }
        ImGui::EndDragDropTarget();
    }

    // แอนิเมชัน Hover ลื่นๆ (Zoom + Glow)
    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    float targetHover = (hovered && hasItem) ? 1.0f : 0.0f;
    g_SlotHoverAnim[slotIdx] += (targetHover - g_SlotHoverAnim[slotIdx]) * (std::min)(1.0f, dt * 14.0f);
    float hoverT = g_SlotHoverAnim[slotIdx];

    // วาดกรอบไฮไลต์ + เอฟเฟกต์เรืองแสงสีมรกต
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (isSelected || hovered || hoverT > 0.02f || (searchActive && searchMatch))
    {
        float alphaMul = g_OpenAnim;
        if (isSelected || (searchActive && searchMatch))
        {
            dl->AddRect(ImVec2(p0.x - 2.0f, p0.y - 2.0f), ImVec2(p1.x + 2.0f, p1.y + 2.0f), IM_COL32(52, 211, 153, static_cast<int>(55 * alphaMul)), 10.0f, 0, 3.0f);
            dl->AddRectFilled(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(28 * alphaMul)), 8.0f);
            dl->AddRect(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(230 * alphaMul)), 8.0f, 0, 1.8f);
        }
        else
        {
            int glowA = static_cast<int>(70.0f * hoverT * alphaMul);
            int bdA = static_cast<int>((130.0f + 90.0f * hoverT) * alphaMul);
            dl->AddRect(ImVec2(p0.x - 2.0f, p0.y - 2.0f), ImVec2(p1.x + 2.0f, p1.y + 2.0f), IM_COL32(52, 211, 153, glowA), 10.0f, 0, 3.0f);
            dl->AddRectFilled(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(20.0f * hoverT * alphaMul)), 8.0f);
            dl->AddRect(p0, p1, IM_COL32(52, 211, 153, bdA), 8.0f, 0, 1.4f);
        }
    }

    // Draw Item Icon, Amount & Thai Name
    if (hasItem)
    {
        float itemAlpha = g_OpenAnim * ((searchActive && !searchMatch) ? 0.22f : 1.0f);
        int a255 = static_cast<int>(255.0f * itemAlpha);
        float zoom = 1.0f + (0.16f * hoverT);
        float baseIcon = (size.x < size.y ? size.x : size.y) * 0.58f;
        float iconSize = baseIcon * zoom;
        float cx = p0.x + size.x * 0.5f;
        float cy = p0.y + (size.y * 0.10f) + baseIcon * 0.5f - (2.0f * hoverT);
        ImVec2 iconMin(cx - iconSize * 0.5f, cy - iconSize * 0.5f);
        ImVec2 iconMax(cx + iconSize * 0.5f, cy + iconSize * 0.5f);

        if (iconTex)
        {
            dl->AddImage((ImTextureID)(intptr_t)iconTex, iconMin, iconMax, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddCircleFilled(ImVec2(cx, cy), iconSize * 0.40f, IM_COL32(52, 211, 153, static_cast<int>(220 * itemAlpha)));
        }

        // Amount (Top-Right)
        char qtyBuf[16];
        snprintf(qtyBuf, sizeof(qtyBuf), "%d", slot.amount);
        ImVec2 qtySz = ImGui::CalcTextSize(qtyBuf);
        dl->AddText(ImVec2(p1.x - qtySz.x - 4.0f, p0.y + 2.0f), IM_COL32(255, 255, 255, a255), qtyBuf);

        // Item Thai Name (Bottom-Center, auto-scaled + clipped to slot)
        ImFont* font = ImGui::GetFont();
        float baseFontSize = ImGui::GetFontSize();
        float maxTextW = size.x - 6.0f;
        ImVec2 nameSz = ImGui::CalcTextSize(meta.name.c_str());
        float drawFontSize = baseFontSize;
        if (nameSz.x > maxTextW && nameSz.x > 1.0f)
        {
            drawFontSize = baseFontSize * (maxTextW / nameSz.x);
            if (drawFontSize < baseFontSize * 0.68f) drawFontSize = baseFontSize * 0.68f;
            nameSz.x *= (drawFontSize / baseFontSize);
            nameSz.y *= (drawFontSize / baseFontSize);
        }
        float nameX = p0.x + (size.x - nameSz.x) * 0.5f;
        if (nameX < p0.x + 3.0f) nameX = p0.x + 3.0f;
        dl->PushClipRect(ImVec2(p0.x + 2.0f, p0.y), ImVec2(p1.x - 2.0f, p1.y), true);
        dl->AddText(font, drawFontSize, ImVec2(nameX, p1.y - nameSz.y - 2.0f), IM_COL32(241, 245, 249, a255), meta.name.c_str());
        dl->PopClipRect();
    }

    ImGui::PopID();
}

static void RenderInventoryUI()
{
    if (!g_InvOpen) return;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    // แอนิเมชัน Fade & Zoom ตอนเปิดกระเป๋า
    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_OpenAnim += (1.0f - g_OpenAnim) * (std::min)(1.0f, dt * 13.0f);
    if (g_OpenAnim > 0.995f) g_OpenAnim = 1.0f;

    float baseTexSize = vp->Size.y * 0.90f;
    if (baseTexSize > 660.0f) baseTexSize = 660.0f;
    if (baseTexSize < 460.0f) baseTexSize = 460.0f;
    float texSize = baseTexSize * (0.93f + 0.07f * g_OpenAnim);

    // จัดให้ตัวกระเป๋าจริงอยู่กลางจอแนวตั้ง
    ImVec2 winPos(center.x - texSize * 0.5f, center.y - texSize * 0.61f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(texSize, texSize + 44.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_BagSessionId);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_OpenAnim);
    if (ImGui::Begin("##VanfestaInv", &g_InvOpen, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 texMin = winPos;
        ImVec2 texMax(winPos.x + texSize, winPos.y + texSize);
        int bgA = static_cast<int>(255.0f * g_OpenAnim);

        // 1. วาดรูปกระเป๋า main.png เดิมเป็นพื้นหลัง
        if (g_MainBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_MainBgTexture, texMin, texMax, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, bgA));
        }
        else
        {
            ImVec2 fbMin(winPos.x + texSize * 0.08f, winPos.y + texSize * 0.27f);
            ImVec2 fbMax(winPos.x + texSize * 0.92f, winPos.y + texSize * 0.97f);
            dl->AddRectFilled(fbMin, fbMax, IM_COL32(15, 25, 32, static_cast<int>(235 * g_OpenAnim)), 12.0f);
            dl->AddRect(fbMin, fbMax, IM_COL32(52, 211, 153, static_cast<int>(140 * g_OpenAnim)), 12.0f, 0, 1.5f);
        }

        // 1.5 ช่องค้นหาไอเท็มตรงรูปแว่นขยายด้านบนกระเป๋า
        ImGui::SetCursorScreenPos(ImVec2(winPos.x + (384.0f / 1024.0f) * texSize, winPos.y + (292.0f / 1024.0f) * texSize));
        ImGui::SetNextItemWidth((320.0f / 1024.0f) * texSize);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.06f, 0.11f, 0.14f, 0.65f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.204f, 0.827f, 0.600f, 0.35f));
        ImGui::InputTextWithHint("##search", "ค้นหาไอเท็ม...", g_SearchBuf, sizeof(g_SearchBuf));
        ImGui::PopStyleColor(2);

        // 2. ปุ่มปิด X มุมขวาบนของแถบหัวกระเป๋า main.png
        ImGui::SetCursorScreenPos(ImVec2(winPos.x + (868.0f / 1024.0f) * texSize, winPos.y + (292.0f / 1024.0f) * texSize));
        if (ImGui::Button("X", ImVec2(24.0f, 22.0f)))
        {
            LogMsg("[UI] Close Button X clicked");
            g_InvOpen = false;
            SendInvPacket(INV_C2S_CLOSE);
        }

        // 3. วาดช่องทั้ง 36 ช่องทับตำแหน่งจริงของ main.png (รองรับ Drag & Drop + ดับเบิลคลิก + คลิกขวา)
        for (int i = 0; i < MAX_INV_SLOTS; ++i)
        {
            float nx, ny, nw, nh;
            GetSlotNormRect(i, nx, ny, nw, nh);
            ImVec2 sp(winPos.x + nx * texSize, winPos.y + ny * texSize);
            ImVec2 sz(nw * texSize, nh * texSize);
            DrawSlot(i, sp, sz);
        }

        // 4. แถบปุ่มด้านล่างกรอบกระเป๋าเมื่อคลิกเลือกไอเท็ม
        InvSlot sel{};
        if (g_SelSlot >= 0 && g_SelSlot < MAX_INV_SLOTS)
        {
            std::lock_guard<std::mutex> lk(g_InvMutex);
            sel = g_Slots[g_SelSlot];
        }

        if (sel.itemId > 0 && sel.amount > 0)
        {
            const ItemMeta meta = GetItemMeta(sel.itemId);
            float barY = winPos.y + (996.0f / 1024.0f) * texSize;
            float barX = winPos.x + (225.0f / 1024.0f) * texSize;
            float barW = (675.0f / 1024.0f) * texSize;

            dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW, barY + 36.0f), IM_COL32(14, 22, 27, 235), 8.0f);
            dl->AddRect(ImVec2(barX, barY), ImVec2(barX + barW, barY + 36.0f), IM_COL32(52, 211, 153, 140), 8.0f);

            ImGui::SetCursorScreenPos(ImVec2(barX + 12.0f, barY + 9.0f));
            ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "%s (x%d)", meta.name.c_str(), sel.amount);

            ImGui::SetCursorScreenPos(ImVec2(barX + barW - 258.0f, barY + 5.0f));
            if (ImGui::Button("ใช้งาน", ImVec2(76.0f, 26.0f)))
            {
                LogMsg("[UI] BarBtn USE slot=%d", g_SelSlot);
                g_InvOpen = false;
                SendInvPacket(INV_C2S_USE_SLOT, g_SelSlot);
                SendInvPacket(INV_C2S_CLOSE);
            }
            ImGui::SameLine();
            if (ImGui::Button("ส่งให้ผู้เล่น", ImVec2(88.0f, 26.0f)))
            {
                LogMsg("[UI] BarBtn GIVE slot=%d", g_SelSlot);
                g_InvOpen = false;
                SendInvPacket(INV_C2S_GIVE_SLOT, g_SelSlot);
            }
            ImGui::SameLine();
            if (ImGui::Button("ทิ้ง 1 ชิ้น", ImVec2(76.0f, 26.0f)))
            {
                LogMsg("[UI] BarBtn DROP slot=%d", g_SelSlot);
                g_InvOpen = false;
                SendInvPacket(INV_C2S_DROP_SLOT, g_SelSlot);
                SendInvPacket(INV_C2S_CLOSE);
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static void RenderHudUI()
{
    HudState hudCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        hudCopy = g_Hud;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    float targetAlpha = hudCopy.active ? 1.0f : 0.0f;
    g_HudAlpha += (targetAlpha - g_HudAlpha) * (std::min)(1.0f, dt * 10.0f);
    if (g_HudAlpha < 0.01f)
    {
        g_HudAlpha = 0.0f;
        return;
    }

    // อ่านเลือดและเกราะแบบเรียลไทม์จาก CPed ของ GTA:SA US 1.0 ทันที (ไม่ต้องรอเซิร์ฟเวอร์ echo กลับ)
    float targetHp  = static_cast<float>(hudCopy.hp);
    float targetArm = static_cast<float>(hudCopy.armour);
    uintptr_t localPed = *reinterpret_cast<uintptr_t*>(0xB6F5F0);
    if (localPed >= 0x10000)
    {
        float rawHp  = *reinterpret_cast<float*>(localPed + 0x540);
        float rawArm = *reinterpret_cast<float*>(localPed + 0x548);
        if (rawHp  >= 0.0f && rawHp  <= 200.0f) targetHp  = (rawHp  > 100.0f) ? 100.0f : rawHp;
        if (rawArm >= 0.0f && rawArm <= 200.0f) targetArm = (rawArm > 100.0f) ? 100.0f : rawArm;
    }

    auto clamp01 = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };
    g_HudSmoothHp    = targetHp;
    g_HudSmoothArm   = targetArm;
    g_HudSmoothFood  = static_cast<float>(hudCopy.food);
    g_HudSmoothWater = static_cast<float>(hudCopy.water);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    float s = vp->Size.y / 720.0f;
    if (s < 0.72f) s = 0.72f;
    if (s > 1.50f) s = 1.50f;

    // กรอบ HUD ใหม่ (hud_bg.png: 1015x247) ชิดขอบซ้ายล่างสุด
    const float hudW = 305.0f * s;
    const float hudH = hudW * (247.0f / 1015.0f);
    const float hudX = 0.0f;
    const float hudY = vp->Size.y - hudH + (2.0f * s);

    auto pt = [&](float px, float py) -> ImVec2
    {
        return ImVec2(hudX + hudW * (px / 1015.0f), hudY + hudH * (py / 247.0f));
    };

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    int a255 = static_cast<int>(255.0f * g_HudAlpha);

    if (g_HudBgTexture)
    {
        dl->AddImage((ImTextureID)(intptr_t)g_HudBgTexture,
            ImVec2(hudX, hudY), ImVec2(hudX + hudW, hudY + hudH),
            ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
    }

    // วาดหลอดเฉียงทับลงในช่องราง (โปร่งแสงเล็กน้อยเพื่อให้เห็นเส้นแบ่งช่องของกรอบ)
    auto drawSlotBar = [&](float topL, float topR, float topY, float botL, float botR, float botY, float pct, ImU32 col)
    {
        float frac = clamp01(pct / 100.0f);
        if (frac <= 0.005f) return;
        float curTopR = topL + (topR - topL) * frac;
        float curBotR = botL + (botR - botL) * frac;
        ImVec2 q[4] = {
            pt(topL, topY),
            pt(curTopR, topY),
            pt(curBotR, botY),
            pt(botL, botY)
        };
        dl->AddConvexPolyFilled(q, 4, col);
    };

    ImU32 hpCol = (g_HudSmoothHp < 25.0f)
        ? IM_COL32(239, 68, 68, static_cast<int>(225.0f * g_HudAlpha))
        : IM_COL32(68, 232, 130, static_cast<int>(220.0f * g_HudAlpha));
    ImU32 armCol = IM_COL32(140, 225, 255, static_cast<int>(225.0f * g_HudAlpha));

    drawSlotBar(273.0f, 783.0f, 102.0f, 260.0f, 770.0f, 126.0f, g_HudSmoothHp, hpCol);
    drawSlotBar(263.0f, 757.0f, 158.0f, 258.0f, 750.0f, 169.0f, g_HudSmoothArm, armCol);

    // สามเหลี่ยมอาหาร (ชี้ขึ้น) และน้ำ (ชี้ลง) เติมตามพื้นที่จริง (sqrt) เพื่อให้ 50% ดูครึ่งช่องพอดีไม่หลอกตา
    auto drawSlotTriangle = [&](float cx, float y0, float y1, float halfW, float pct, ImU32 col, bool pointUp)
    {
        float frac = clamp01(pct / 100.0f);
        if (frac <= 0.005f) return;
        if (pointUp)
        {
            float hFrac = 1.0f - sqrtf(1.0f - frac);
            float fillY = y1 - (y1 - y0) * hFrac;
            float hw = halfW * (1.0f - hFrac);
            ImVec2 q[4] = {
                pt(cx - hw, fillY),
                pt(cx + hw, fillY),
                pt(cx + halfW, y1),
                pt(cx - halfW, y1)
            };
            dl->AddConvexPolyFilled(q, 4, col);
        }
        else
        {
            float hFrac = sqrtf(frac);
            float fillY = y1 - (y1 - y0) * hFrac;
            float hw = halfW * hFrac;
            dl->AddTriangleFilled(
                pt(cx - hw, fillY),
                pt(cx + hw, fillY),
                pt(cx, y1),
                col);
        }
    };

    ImU32 foodCol  = IM_COL32(255, 165, 20, static_cast<int>(205.0f * g_HudAlpha));
    ImU32 waterCol = IM_COL32(20, 185, 255, static_cast<int>(205.0f * g_HudAlpha));
    drawSlotTriangle(857.0f, 105.0f, 174.0f, 44.0f, g_HudSmoothFood,  foodCol,  true);
    drawSlotTriangle(932.0f,  99.0f, 171.0f, 37.0f, g_HudSmoothWater, waterCol, false);

    // วาดไอคอนเบอร์เกอร์และหยดน้ำทับด้านบนหลอดสีให้เห็นชัดเจน
    if (g_HudFoodIconTex)
    {
        dl->AddImage((ImTextureID)(intptr_t)g_HudFoodIconTex,
            pt(838.0f, 134.0f), pt(876.0f, 164.0f),
            ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
    }
    if (g_HudWaterIconTex)
    {
        dl->AddImage((ImTextureID)(intptr_t)g_HudWaterIconTex,
            pt(918.0f, 104.0f), pt(946.0f, 136.0f),
            ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
    }
}

// ============================================================================
// [GTA 6 3D RADAR] แผนที่เอียง 3 มิติ + สีเปลี่ยนตามกลางวัน/กลางคืน + Blips
// ============================================================================
static bool g_VanillaRadarPatched = false;
static void SuppressVanillaRadar()
{
    if (g_VanillaRadarPatched) return;
    DWORD oldProt = 0;
    void* addr = reinterpret_cast<void*>(0x58A330); // CHud::DrawRadar() in GTA:SA US 1.0
    if (VirtualProtect(addr, 1, PAGE_EXECUTE_READWRITE, &oldProt))
    {
        *reinterpret_cast<uint8_t*>(addr) = 0xC3; // RET
        VirtualProtect(addr, 1, oldProt, &oldProt);
        g_VanillaRadarPatched = true;
    }
}

static void RenderGta6RadarUI()
{
    if (g_HudAlpha < 0.01f || !g_RadarMapTexture) return;
    SuppressVanillaRadar();

    uintptr_t localPed = *reinterpret_cast<uintptr_t*>(0xB6F5F0);
    if (localPed < 0x10000) return;

    // อ่านพิกัดผู้เล่น (CEntity::GetPosition via matrix/pos at +0x14 -> +0x30 or simplePlaceable +0x04)
    float px = 0.0f, py = 0.0f;
    uintptr_t matPtr = *reinterpret_cast<uintptr_t*>(localPed + 0x14);
    if (matPtr >= 0x10000)
    {
        px = *reinterpret_cast<float*>(matPtr + 0x30);
        py = *reinterpret_cast<float*>(matPtr + 0x34);
    }
    else
    {
        px = *reinterpret_cast<float*>(localPed + 0x04);
        py = *reinterpret_cast<float*>(localPed + 0x08);
    }

    // อ่านมุมหันของกล้องในโลก XY (TheCamera.m_matMatrix.up at 0xB6F9CC)
    float camFx = *reinterpret_cast<float*>(0xB6F9CC);
    float camFy = *reinterpret_cast<float*>(0xB6F9D0);
    float camYaw = atan2f(camFx, camFy); // 0 = North (+Y), +PI/2 = East (+X)

    // อ่านความเร็วรถเพื่อซูมออกอัตโนมัติเวลาขับเร็ว
    float speedZoom = 1.0f;
    uintptr_t veh = *reinterpret_cast<uintptr_t*>(0xBA18FC);
    if (veh >= 0x10000)
    {
        float vx = *reinterpret_cast<float*>(veh + 0x44);
        float vy = *reinterpret_cast<float*>(veh + 0x48);
        float spd = sqrtf(vx * vx + vy * vy) * 180.0f;
        speedZoom = 1.0f + (std::min)(0.55f, spd / 240.0f);
    }

    // อ่านเวลาในเกมเพื่อปรับโทนสี กลางวัน / กลางคืน
    uint8_t gameHour = *reinterpret_cast<uint8_t*>(0xB70153);
    uint8_t gameMin  = *reinterpret_cast<uint8_t*>(0xB70152);
    float timeF = static_cast<float>(gameHour) + static_cast<float>(gameMin) / 60.0f;
    float dayFactor = 0.0f;
    if (timeF >= 6.0f && timeF <= 18.0f)
    {
        if (timeF < 8.0f)       dayFactor = (timeF - 6.0f) / 2.0f;
        else if (timeF > 16.0f) dayFactor = (18.0f - timeF) / 2.0f;
        else                    dayFactor = 1.0f;
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    float s = vp->Size.y / 720.0f;
    if (s < 0.72f) s = 0.72f;
    if (s > 1.50f) s = 1.50f;

    const float hudW = 305.0f * s;
    const float hudH = hudW * (247.0f / 1015.0f);
    const float hudY = vp->Size.y - hudH + (2.0f * s);

    // กรอบเรดาร์ 3 มิติเหนือ HUD ซ้ายล่าง
    const float rW = 248.0f * s;
    const float rH = 148.0f * s;
    const float rX = 16.0f * s;
    const float rY = hudY - rH - 8.0f * s;
    const float roundR = 10.0f * s;
    int a255 = static_cast<int>(255.0f * g_HudAlpha);

    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // พื้นหลังกระจกเข้ม (เปลี่ยนโทนเล็กน้อยตามกลางวัน/กลางคืน)
    int bgR = static_cast<int>(10 + 12 * dayFactor);
    int bgG = static_cast<int>(16 + 16 * dayFactor);
    int bgB = static_cast<int>(28 + 14 * dayFactor);
    dl->AddRectFilled(ImVec2(rX, rY), ImVec2(rX + rW, rY + rH), IM_COL32(bgR, bgG, bgB, static_cast<int>(215.0f * g_HudAlpha)), roundR);

    // ค่า Perspective Projection 3 มิติ
    const float viewRange = 230.0f * speedZoom; // ระยะโลก (เมตร) จากศูนย์กลางเรดาร์
    const float centerScreenX = rX + rW * 0.50f;
    const float centerScreenY = rY + rH * 0.66f; // จุดผู้เล่นอยู่ค่อนไปด้านล่างเหมือน GTA 6
    const float tiltPitch = 0.52f;               // มุมเอียง 3 มิติ
    const float perspStrength = 0.58f;           // ความลู่เข้าด้านบน

    auto worldToRadar3D = [&](float wx, float wy, ImVec2& outPt, bool& inFront)
    {
        float dx = wx - px;
        float dy = wy - py;
        float c = cosf(camYaw);
        float sn = sinf(camYaw);
        // หมุนพิกัดโลกให้ตรงกับมุมกล้อง (up = forward)
        float rx = dx * c - dy * sn;
        float ry = dx * sn + dy * c;

        // Normalize [-1..1] ในช่วง viewRange
        float nx = rx / viewRange;
        float ny = ry / viewRange; // +ny = ข้างหน้า (บนจอ)

        float depth = 1.0f + ny * perspStrength;
        if (depth < 0.22f) { depth = 0.22f; inFront = false; }
        else { inFront = true; }

        float sx = centerScreenX + (nx / depth) * (rW * 0.56f);
        float sy = centerScreenY - (ny / depth) * (rH * 0.62f * tiltPitch * 1.65f);
        outPt = ImVec2(sx, sy);
    };

    auto worldToMapUV = [](float wx, float wy) -> ImVec2
    {
        float u = (wx + 3000.0f) / 6000.0f;
        float v = (3000.0f - wy) / 6000.0f;
        return ImVec2(u, v);
    };

    // โทนสีแผนที่ กลางวัน (สว่างคม) <-> กลางคืน (น้ำเงิน-เทาเข้มแบบ GTA 6)
    int mapR = static_cast<int>(108 + 132 * dayFactor);
    int mapG = static_cast<int>(136 + 108 * dayFactor);
    int mapB = static_cast<int>(182 + 64 * dayFactor);
    ImU32 mapTint = IM_COL32(mapR, mapG, mapB, static_cast<int>(242.0f * g_HudAlpha));

    // วาดแผนที่แบบ Subdivided 3D Perspective Grid (10x8) เพื่อให้ถนนเอียงสวยสมจริงไม่เบี้ยว
    dl->PushClipRect(ImVec2(rX + 2.0f, rY + 2.0f), ImVec2(rX + rW - 2.0f, rY + rH - 2.0f), true);
    {
        const int GX = 10, GY = 8;
        const float minLocal = -viewRange * 1.85f;
        const float maxLocal =  viewRange * 1.85f;
        const float minFwd   = -viewRange * 0.85f;
        const float maxFwd   =  viewRange * 2.55f;

        float c = cosf(camYaw);
        float sn = sinf(camYaw);

        ImVec2 pts[11][9];
        ImVec2 uvs[11][9];
        for (int ix = 0; ix <= GX; ++ix)
        {
            float tx = static_cast<float>(ix) / GX;
            float lx = minLocal + (maxLocal - minLocal) * tx;
            for (int iy = 0; iy <= GY; ++iy)
            {
                float ty = static_cast<float>(iy) / GY;
                float ly = minFwd + (maxFwd - minFwd) * ty;

                // Local -> World
                float wx = px + (lx * c + ly * sn);
                float wy = py + (-lx * sn + ly * c);

                float nx = lx / viewRange;
                float ny = ly / viewRange;
                float depth = 1.0f + ny * perspStrength;
                if (depth < 0.25f) depth = 0.25f;

                pts[ix][iy] = ImVec2(
                    centerScreenX + (nx / depth) * (rW * 0.56f),
                    centerScreenY - (ny / depth) * (rH * 0.62f * tiltPitch * 1.65f)
                );
                uvs[ix][iy] = worldToMapUV(wx, wy);
            }
        }

        for (int ix = 0; ix < GX; ++ix)
        {
            for (int iy = 0; iy < GY; ++iy)
            {
                // Clockwise winding (top-left -> top-right -> bottom-right -> bottom-left)
                // so D3DRS_CULLMODE=D3DCULL_CCW never culls the map quads
                dl->AddImageQuad(
                    (ImTextureID)(intptr_t)g_RadarMapTexture,
                    pts[ix][iy + 1], pts[ix + 1][iy + 1], pts[ix + 1][iy], pts[ix][iy],
                    uvs[ix][iy + 1], uvs[ix + 1][iy + 1], uvs[ix + 1][iy], uvs[ix][iy],
                    mapTint
                );
            }
        }

        // เงาฟุ้งขอบบนของเรดาร์ให้ดูมีมิติแบบ GTA 6
        dl->AddRectFilledMultiColor(
            ImVec2(rX, rY), ImVec2(rX + rW, rY + 26.0f * s),
            IM_COL32(bgR, bgG, bgB, static_cast<int>(185.0f * g_HudAlpha)),
            IM_COL32(bgR, bgG, bgB, static_cast<int>(185.0f * g_HudAlpha)),
            IM_COL32(bgR, bgG, bgB, 0),
            IM_COL32(bgR, bgG, bgB, 0)
        );
    }
    dl->PopClipRect();

    // วาด Blips จาก CRadar::ms_RadarTrace (0xBA86F0, 175 slots, stride 0x28)
    const uintptr_t traceBase = 0xBA86F0;
    for (int i = 0; i < 175; ++i)
    {
        uintptr_t tr = traceBase + static_cast<uintptr_t>(i) * 0x28;
        uint8_t blipDisplay = *reinterpret_cast<uint8_t*>(tr + 0x27);
        uint8_t tracking    = *reinterpret_cast<uint8_t*>(tr + 0x24);
        if (blipDisplay == 0 || tracking == 0) continue;

        float bx = *reinterpret_cast<float*>(tr + 0x08);
        float by = *reinterpret_cast<float*>(tr + 0x0C);
        uint32_t col = *reinterpret_cast<uint32_t*>(tr + 0x00);
        uint8_t sprite = *reinterpret_cast<uint8_t*>(tr + 0x22);

        ImVec2 bp;
        bool inFront = true;
        worldToRadar3D(bx, by, bp, inFront);

        // Clamp ให้อยู่ในขอบเรดาร์ถ้าไกลออกไป (เหมือน Blip ขอบจอในภาพ GTA 6)
        float pad = 7.0f * s;
        if (!inFront) bp.y = rY + rH - pad;
        bp.x = (std::max)(rX + pad, (std::min)(rX + rW - pad, bp.x));
        bp.y = (std::max)(rY + pad, (std::min)(rY + rH - pad, bp.y));

        ImU32 bCol = IM_COL32(56, 189, 248, a255);
        if (sprite == 0)
        {
            uint8_t cr = static_cast<uint8_t>((col >> 24) & 0xFF);
            uint8_t cg = static_cast<uint8_t>((col >> 16) & 0xFF);
            uint8_t cb = static_cast<uint8_t>((col >> 8) & 0xFF);
            if (cr == 0 && cg == 0 && cb == 0) { cr = 250; cg = 204; cb = 21; }
            bCol = IM_COL32(cr, cg, cb, a255);
        }
        else if (sprite == 41 || sprite == 52 || sprite == 19) bCol = IM_COL32(250, 204, 21, a255);
        else if (sprite == 22 || sprite == 30) bCol = IM_COL32(74, 222, 128, a255);

        dl->AddCircleFilled(bp, 4.2f * s, IM_COL32(10, 15, 25, a255));
        dl->AddCircleFilled(bp, 2.8f * s, bCol);
    }

    // ตัว N (ทิศเหนือ) บนขอบเรดาร์
    {
        float nx = sinf(-camYaw);
        float ny = cosf(-camYaw);
        float ex = centerScreenX + nx * (rW * 0.48f);
        float ey = (rY + rH * 0.5f) - ny * (rH * 0.48f);
        ex = (std::max)(rX + 9.0f * s, (std::min)(rX + rW - 9.0f * s, ex));
        ey = (std::max)(rY + 9.0f * s, (std::min)(rY + rH - 9.0f * s, ey));
        dl->AddCircleFilled(ImVec2(ex, ey), 7.5f * s, IM_COL32(12, 18, 28, static_cast<int>(230.0f * g_HudAlpha)));
        dl->AddText(ImVec2(ex - 4.0f * s, ey - 6.5f * s), IM_COL32(248, 250, 252, a255), "N");
    }

    // ลูกศรผู้เล่นตรงจุดศูนย์กลาง (ชี้ตามมุมหันตัวละครเทียบกล้อง)
    {
        float pedRot = *reinterpret_cast<float*>(localPed + 0x558);
        float relAng = (-pedRot) - camYaw;
        float ca = cosf(relAng), sa = sinf(relAng);
        auto rotPt = [&](float lx, float ly) -> ImVec2
        {
            return ImVec2(centerScreenX + lx * ca - ly * sa, centerScreenY + lx * sa + ly * ca);
        };
        float sz = 7.5f * s;
        ImVec2 pTip   = rotPt(0.0f, -sz * 1.15f);
        ImVec2 pLeft  = rotPt(-sz * 0.85f, sz * 0.85f);
        ImVec2 pTail  = rotPt(0.0f, sz * 0.35f);
        ImVec2 pRight = rotPt(sz * 0.85f, sz * 0.85f);
        ImVec2 arrow[4] = { pTip, pRight, pTail, pLeft };
        dl->AddConvexPolyFilled(arrow, 4, IM_COL32(255, 255, 255, a255));
        dl->AddPolyline(arrow, 4, IM_COL32(15, 23, 42, a255), true, 1.4f * s);
    }

    // กรอบเรดาร์สไตล์ GTA 6 + Vanfesta Glow
    ImU32 borderCol = (dayFactor > 0.5f)
        ? IM_COL32(148, 163, 184, static_cast<int>(200.0f * g_HudAlpha))
        : IM_COL32(56, 189, 248, static_cast<int>(185.0f * g_HudAlpha));
    dl->AddRect(ImVec2(rX, rY), ImVec2(rX + rW, rY + rH), borderCol, roundR, 0, 2.0f * s);
}

static void RenderPromptUI()
{
    PromptState prCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        prCopy = g_Prompt;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    float targetAlpha = (prCopy.active && !IsAnyUiOpen()) ? 1.0f : 0.0f;
    g_PromptAlpha += (targetAlpha - g_PromptAlpha) * (std::min)(1.0f, dt * 14.0f);
    if (g_PromptAlpha < 0.01f)
    {
        g_PromptAlpha = 0.0f;
        return;
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImFont* font = ImGui::GetFont();
    float baseSz = ImGui::GetFontSize();
    float titleSz = baseSz * 1.02f;
    float hintSz  = baseSz * 0.88f;

    ImVec2 keyTextSz   = font->CalcTextSizeA(titleSz, FLT_MAX, 0.0f, prCopy.key.c_str());
    ImVec2 titleTextSz = font->CalcTextSizeA(titleSz, FLT_MAX, 0.0f, prCopy.title.c_str());
    ImVec2 hintTextSz  = font->CalcTextSizeA(hintSz,  FLT_MAX, 0.0f, prCopy.hint.c_str());

    const float keyBox   = 28.0f;
    const float padX     = 12.0f;
    const float gapX     = 10.0f;
    const float pillH    = 42.0f;
    const float textW    = (std::max)(titleTextSz.x, hintTextSz.x);
    const float pillW    = padX + keyBox + gapX + textW + padX + 4.0f;

    float slideY = (1.0f - g_PromptAlpha) * 6.0f;
    float x0 = vp->GetCenter().x - pillW * 0.5f;
    float y0 = vp->Size.y - pillH - 28.0f + slideY;

    // แปลงพิกัด 3D ในโลก GTA:SA (wx, wy, wz) เป็นพิกัดบนหน้าจอ 2D แทนที่ Text3D
    struct RwV3d { float x, y, z; };
    using CalcScreenCoors_t = bool(__cdecl*)(const RwV3d*, RwV3d*, float*, float*, bool, bool);
    static auto CalcScreenCoors = reinterpret_cast<CalcScreenCoors_t>(0x71DAB0);
    RwV3d worldPos{ prCopy.wx, prCopy.wy, prCopy.wz };
    RwV3d screenPos{};
    float sw = 0.0f, sh = 0.0f;
    if (CalcScreenCoors(&worldPos, &screenPos, &sw, &sh, true, true) && screenPos.z > 0.1f)
    {
        x0 = screenPos.x - pillW * 0.5f;
        y0 = screenPos.y - pillH * 0.5f + slideY;
        if (x0 < 8.0f) x0 = 8.0f;
        if (x0 + pillW > vp->Size.x - 8.0f) x0 = vp->Size.x - pillW - 8.0f;
        if (y0 < 8.0f) y0 = 8.0f;
        if (y0 + pillH > vp->Size.y - 8.0f) y0 = vp->Size.y - pillH - 8.0f;
    }
    else
    {
        return; // อยู่นอกมุมกล้อง ไม่ต้องวาด
    }
    ImVec2 p0(x0, y0);
    ImVec2 p1(x0 + pillW, y0 + pillH);

    int aBg  = static_cast<int>(228.0f * g_PromptAlpha);
    int aRim = static_cast<int>(185.0f * g_PromptAlpha);
    int aTxt = static_cast<int>(255.0f * g_PromptAlpha);

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(p0.x + 2.0f, p0.y + 3.0f), ImVec2(p1.x + 2.0f, p1.y + 3.0f),
        IM_COL32(0, 0, 0, static_cast<int>(110.0f * g_PromptAlpha)), 10.0f);
    dl->AddRectFilled(p0, p1, IM_COL32(11, 19, 25, aBg), 10.0f);
    dl->AddRect(p0, p1, IM_COL32(52, 211, 153, aRim), 10.0f, 0, 1.3f);

    // ปุ่มคีย์ลัด [ Y ] / [ N ] เรืองแสงมรกตด้านซ้าย
    ImVec2 k0(x0 + padX, y0 + (pillH - keyBox) * 0.5f);
    ImVec2 k1(k0.x + keyBox, k0.y + keyBox);
    dl->AddRectFilled(k0, k1, IM_COL32(16, 78, 59, static_cast<int>(235.0f * g_PromptAlpha)), 7.0f);
    dl->AddRect(k0, k1, IM_COL32(52, 211, 153, aTxt), 7.0f, 0, 1.4f);
    dl->AddText(font, titleSz,
        ImVec2(k0.x + (keyBox - keyTextSz.x) * 0.5f, k0.y + (keyBox - keyTextSz.y) * 0.5f - 0.5f),
        IM_COL32(255, 255, 255, aTxt), prCopy.key.c_str());

    // ชื่อจุด + คำแนะนำสั้นๆ ด้านขวา
    float tx = k1.x + gapX;
    float ty1 = y0 + 6.0f;
    float ty2 = y0 + 22.0f;
    dl->AddText(font, titleSz, ImVec2(tx, ty1), IM_COL32(241, 245, 249, aTxt), prCopy.title.c_str());
    dl->AddText(font, hintSz,  ImVec2(tx, ty2), IM_COL32(52, 211, 153, aTxt),  prCopy.hint.c_str());
}

static void RenderSpeedometerUI()
{
    SpeedoState st{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        st = g_Speedo;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;

    float targetAlpha = st.active ? 1.0f : 0.0f;
    g_SpeedoAlpha += (targetAlpha - g_SpeedoAlpha) * (std::min)(1.0f, dt * 10.0f);
    if (g_SpeedoAlpha < 0.01f && !st.active) return;

    g_SmoothSpeed += (static_cast<float>(st.speed) - g_SmoothSpeed) * (std::min)(1.0f, dt * 14.0f);
    g_SmoothRpm   += (static_cast<float>(st.rpm) - g_SmoothRpm) * (std::min)(1.0f, dt * 12.0f);
    g_SmoothFuel  += (static_cast<float>(st.fuel) - g_SmoothFuel) * (std::min)(1.0f, dt * 8.0f);
    g_SmoothHp    += (static_cast<float>(st.healthPct) - g_SmoothHp) * (std::min)(1.0f, dt * 8.0f);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    float w = vp->Size.x * 0.31f;
    if (w < 340.0f) w = 340.0f;
    if (w > 450.0f) w = 450.0f;
    float h = w * (368.0f / 1024.0f);

    ImVec2 winPos((vp->Size.x - w) * 0.5f, vp->Size.y - (h * (345.0f / 368.0f)) - 2.0f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar
                           | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_SpeedoAlpha);
    if (ImGui::Begin("##VanfestaSpeedo", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_SpeedoAlpha);

        if (g_SpeedoBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_SpeedoBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(14, 22, 27, static_cast<int>(220 * g_SpeedoAlpha)), 18.0f);
        }

        // 1. SPEED (ซ้าย)
        char spdBuf[16];
        snprintf(spdBuf, sizeof(spdBuf), "%d", static_cast<int>(g_SmoothSpeed + 0.5f));
        ImFont* numFont = g_BigFont ? g_BigFont : ImGui::GetFont();
        float numSize = h * 0.27f;
        ImVec2 spdSz = numFont->CalcTextSizeA(numSize, FLT_MAX, 0.0f, spdBuf);
        dl->AddText(numFont, numSize,
            ImVec2(p0.x + w * 0.210f - spdSz.x * 0.5f, p0.y + h * 0.495f - spdSz.y * 0.5f),
            IM_COL32(255, 255, 255, a255), spdBuf);

        // 2. ชื่อรถ (กลางบน ตรงกลางระหว่างขอบบนกับตัวรถ)
        ImVec2 nameSz = ImGui::CalcTextSize(st.vehName.c_str());
        dl->AddText(ImVec2(p0.x + w * 0.500f - nameSz.x * 0.5f, p0.y + h * (122.0f / 368.0f) - nameSz.y * 0.5f),
            IM_COL32(226, 232, 240, a255), st.vehName.c_str());

        // 3. สถานะ Lock (bit1) & Engine (bit0)
        bool engineOn = (st.flags & 1) != 0;
        bool locked   = (st.flags & 2) != 0;
        if (locked)
        {
            dl->AddCircleFilled(ImVec2(p0.x + w * 0.440f, p0.y + h * 0.545f), h * 0.036f, IM_COL32(14, 165, 233, static_cast<int>(130 * g_SpeedoAlpha)), 20);
        }
        if (!engineOn)
        {
            dl->AddCircleFilled(ImVec2(p0.x + w * 0.440f, p0.y + h * 0.655f), h * 0.042f, IM_COL32(15, 23, 30, static_cast<int>(175 * g_SpeedoAlpha)), 20);
        }

        // 4. แถบแนวตั้ง C - H สภาพเครื่องยนต์ (วัดจาก speedo_bg.png: H=180..189, C=267..275 -> หลอดอยู่ 195..261)
        float hpT = (std::max)(0.0f, (std::min)(1.0f, g_SmoothHp / 100.0f));
        ImVec2 hpMin(p0.x + w * (566.0f / 1024.0f), p0.y + h * (195.0f / 368.0f));
        ImVec2 hpMax(p0.x + w * (576.0f / 1024.0f), p0.y + h * (261.0f / 368.0f));
        dl->AddRectFilled(hpMin, hpMax, IM_COL32(45, 58, 70, static_cast<int>(180 * g_SpeedoAlpha)), 3.0f);
        float hpFillTop = hpMax.y - (hpMax.y - hpMin.y) * hpT;
        ImU32 hpCol = (g_SmoothHp >= 50.0f) ? IM_COL32(14, 165, 233, a255)
                    : ((g_SmoothHp >= 25.0f) ? IM_COL32(245, 158, 11, a255) : IM_COL32(239, 68, 68, a255));
        if (hpT > 0.01f)
            dl->AddRectFilled(ImVec2(hpMin.x, hpFillTop), hpMax, hpCol, 3.0f);

        // 5. แถบแนวนอนน้ำมันรถ (วัดจากหัวจ่ายน้ำมัน X=570..583, Y=295..314)
        float fuelT = (std::max)(0.0f, (std::min)(1.0f, g_SmoothFuel / 100.0f));
        ImVec2 fMin(p0.x + w * (435.0f / 1024.0f), p0.y + h * (298.0f / 368.0f));
        ImVec2 fMax(p0.x + w * (562.0f / 1024.0f), p0.y + h * (311.0f / 368.0f));
        dl->AddRectFilled(fMin, fMax, IM_COL32(35, 45, 55, static_cast<int>(200 * g_SpeedoAlpha)), 4.0f);
        ImU32 fuelCol = (g_SmoothFuel > 20.0f) ? IM_COL32(14, 165, 233, a255) : IM_COL32(239, 68, 68, a255);
        if (fuelT > 0.01f)
            dl->AddRectFilled(fMin, ImVec2(fMin.x + (fMax.x - fMin.x) * fuelT, fMax.y), fuelCol, 4.0f);

        // 6. GEAR (ขวาของคำว่า GEAR ไม่ทับคำว่า GEAR)
        char gearBuf[8];
        if (st.gear == 0) snprintf(gearBuf, sizeof(gearBuf), "N");
        else if (st.gear == 255) snprintf(gearBuf, sizeof(gearBuf), "R");
        else snprintf(gearBuf, sizeof(gearBuf), "%d", st.gear);
        ImVec2 gearSz = numFont->CalcTextSizeA(numSize, FLT_MAX, 0.0f, gearBuf);
        dl->AddText(numFont, numSize,
            ImVec2(p0.x + w * 0.812f - gearSz.x * 0.5f, p0.y + h * 0.440f - gearSz.y * 0.5f),
            IM_COL32(255, 255, 255, a255), gearBuf);

        // 7. แถบ RPM ใต้คำว่า RPM / x1000
        float rpmT = (std::max)(0.0f, (std::min)(1.0f, g_SmoothRpm / 8000.0f));
        ImVec2 rMin(p0.x + w * 0.700f, p0.y + h * 0.728f);
        ImVec2 rMax(p0.x + w * 0.826f, p0.y + h * 0.752f);
        dl->AddRectFilled(rMin, rMax, IM_COL32(35, 45, 55, static_cast<int>(190 * g_SpeedoAlpha)), 3.0f);
        ImU32 rpmCol = (g_SmoothRpm > 6400.0f) ? IM_COL32(239, 68, 68, a255) : IM_COL32(14, 165, 233, a255);
        if (rpmT > 0.01f)
            dl->AddRectFilled(rMin, ImVec2(rMin.x + (rMax.x - rMin.x) * rpmT, rMax.y), rpmCol, 3.0f);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

static void RenderShopUI()
{
    if (!g_ShopOpen) return;

    ShopState shopCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        shopCopy = g_Shop;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_ShopAnim += (1.0f - g_ShopAnim) * (std::min)(1.0f, dt * 13.0f);
    if (g_ShopAnim > 0.995f) g_ShopAnim = 1.0f;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    float baseW = vp->Size.x * 0.48f;
    if (baseW < 520.0f) baseW = 520.0f;
    if (baseW > 700.0f) baseW = 700.0f;
    float w = baseW * (0.94f + 0.06f * g_ShopAnim);
    float h = w * (606.0f / 1159.0f);

    ImVec2 winPos(center.x - w * 0.5f, center.y - h * 0.5f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_ShopSessionId + 10000);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_ShopAnim);
    if (ImGui::Begin("##VanfestaShop", &g_ShopOpen, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_ShopAnim);

        if (g_ShopBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_ShopBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(14, 22, 27, static_cast<int>(240 * g_ShopAnim)), 12.0f);
            dl->AddRect(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(160 * g_ShopAnim)), 12.0f, 0, 1.5f);
        }

        // Header: ชื่อร้านค้า + ช่องค้นหา + เงินสด + ปุ่มปิด X (พ้นโลโก้ซ้ายพอดี)
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * 0.365f, p0.y + h * 0.142f));
        ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "%s", shopCopy.shopName.c_str());

        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * 0.485f, p0.y + h * 0.128f));
        ImGui::SetNextItemWidth(w * 0.20f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.05f, 0.09f, 0.12f, 0.75f));
        ImGui::InputTextWithHint("##shopsearch", "ค้นหา...", g_ShopSearchBuf, sizeof(g_ShopSearchBuf));
        ImGui::PopStyleColor();

        char cashBuf[32];
        snprintf(cashBuf, sizeof(cashBuf), "$%d", shopCopy.playerCash);
        ImVec2 cashSz = ImGui::CalcTextSize(cashBuf);
        dl->AddText(ImVec2(p0.x + w * 0.842f - cashSz.x, p0.y + h * 0.144f), IM_COL32(52, 211, 153, a255), cashBuf);

        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * 0.882f, p0.y + h * 0.105f));
        if (ImGui::InvisibleButton("##shopclose", ImVec2(w * 0.060f, h * 0.090f)))
        {
            g_ShopOpen = false;
            SendShopClose();
        }

        // ฝั่งซ้าย: ตารางสินค้า Scroll เลื่อนได้ไม่จำกัด (4 คอลัมน์ พอดีกรอบในของ shop_bg.png)
        ImVec2 gridPos(p0.x + w * 0.068f, p0.y + h * 0.308f);
        ImVec2 gridSize(w * 0.542f, h * 0.560f);
        ImGui::SetCursorScreenPos(gridPos);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        ImGui::BeginChild("##ShopScroll", gridSize, false);

        auto toLowerStr = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        std::string query = toLowerStr(g_ShopSearchBuf);

        const float padX = 6.0f;
        const float cardW = (gridSize.x - 14.0f - padX * 3.0f) / 4.0f;
        const float cardH = cardW * 1.06f;
        int col = 0;

        for (int idx = 0; idx < static_cast<int>(shopCopy.items.size()); ++idx)
        {
            const ShopItemEntry& entry = shopCopy.items[idx];
            ItemMeta meta = GetItemMeta(entry.itemId);
            if (!query.empty())
            {
                if (toLowerStr(meta.name).find(query) == std::string::npos &&
                    toLowerStr(meta.desc).find(query) == std::string::npos)
                {
                    continue;
                }
            }

            if (col > 0) ImGui::SameLine(0.0f, padX);

            ImGui::PushID(idx);
            ImVec2 c0 = ImGui::GetCursorScreenPos();
            ImVec2 c1(c0.x + cardW, c0.y + cardH);
            ImGui::InvisibleButton("##card", ImVec2(cardW, cardH));
            bool hov = ImGui::IsItemHovered();
            bool sel = (g_ShopSelIdx == idx);

            if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
            {
                g_ShopSelIdx = idx;
                g_ShopBuyQty = 1;
            }
            if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                g_ShopSelIdx = idx;
                g_ShopOpen = false;
                SendShopBuy(shopCopy.shopId, entry.itemId, 1);
                SendShopClose();
            }

            ImDrawList* cdl = ImGui::GetWindowDrawList();
            ImU32 bgCol = sel ? IM_COL32(20, 48, 46, 225) : (hov ? IM_COL32(28, 44, 54, 215) : IM_COL32(18, 28, 35, 195));
            ImU32 bdCol = sel ? IM_COL32(52, 211, 153, 240) : (hov ? IM_COL32(56, 189, 248, 170) : IM_COL32(51, 75, 89, 130));
            cdl->AddRectFilled(c0, c1, bgCol, 6.0f);
            cdl->AddRect(c0, c1, bdCol, 6.0f, 0, sel ? 1.6f : 1.0f);

            IDirect3DTexture9* iconTex = GetOrLoadIcon(meta.iconFile);
            float iSz = cardH * 0.42f;
            ImVec2 iMin(c0.x + (cardW - iSz) * 0.5f, c0.y + cardH * 0.10f);
            ImVec2 iMax(iMin.x + iSz, iMin.y + iSz);
            if (iconTex)
                cdl->AddImage((ImTextureID)(intptr_t)iconTex, iMin, iMax);
            else
                cdl->AddCircleFilled(ImVec2((iMin.x + iMax.x) * 0.5f, (iMin.y + iMax.y) * 0.5f), iSz * 0.38f, IM_COL32(52, 211, 153, 220));

            ImVec2 nSz = ImGui::CalcTextSize(meta.name.c_str());
            cdl->AddText(ImVec2(c0.x + (cardW - nSz.x) * 0.5f, c0.y + cardH * 0.57f), IM_COL32(241, 245, 249, 255), meta.name.c_str());

            char pBuf[24];
            snprintf(pBuf, sizeof(pBuf), "$%d", entry.price);
            ImVec2 pSz = ImGui::CalcTextSize(pBuf);
            cdl->AddText(ImVec2(c0.x + (cardW - pSz.x) * 0.5f, c0.y + cardH * 0.75f), IM_COL32(52, 211, 153, 255), pBuf);

            ImGui::PopID();
            col = (col + 1) % 4;
        }

        if (shopCopy.items.empty())
        {
            ImGui::TextDisabled("ยังไม่มีสินค้า (/addshopitem)");
        }

        ImGui::EndChild();
        ImGui::PopStyleColor(2);

        // ฝั่งขวา: พรีวิวสินค้า + จำนวน +/- + ปุ่มซื้อเลย (วัดพิกัดจริงจาก shop_bg.png: X=808..1100, Y=184..551)
        ImVec2 rightPos(p0.x + w * (822.0f / 1159.0f), p0.y + h * (196.0f / 606.0f));
        ImVec2 rightSize(w * (264.0f / 1159.0f), h * (343.0f / 606.0f));
        ImGui::SetCursorScreenPos(rightPos);
        ImGui::BeginChild("##ShopCheckout", rightSize, false, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);

        if (g_ShopSelIdx >= 0 && g_ShopSelIdx < static_cast<int>(shopCopy.items.size()))
        {
            const ShopItemEntry& selItem = shopCopy.items[g_ShopSelIdx];
            ItemMeta meta = GetItemMeta(selItem.itemId);
            IDirect3DTexture9* iconTex = GetOrLoadIcon(meta.iconFile);

            float pSz = rightSize.x * 0.23f;
            ImGui::SetCursorPosX((rightSize.x - pSz) * 0.5f);
            if (iconTex)
                ImGui::Image((ImTextureID)(intptr_t)iconTex, ImVec2(pSz, pSz));
            else
                ImGui::Dummy(ImVec2(pSz, pSz));

            ImVec2 nmSz = ImGui::CalcTextSize(meta.name.c_str());
            ImGui::SetCursorPosX((rightSize.x - nmSz.x) * 0.5f);
            ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "%s", meta.name.c_str());

            if (!meta.desc.empty())
            {
                ImVec2 dSz = ImGui::CalcTextSize(meta.desc.c_str(), nullptr, false, rightSize.x - 10.0f);
                if (dSz.x < rightSize.x - 10.0f)
                    ImGui::SetCursorPosX((rightSize.x - dSz.x) * 0.5f);
                ImGui::PushTextWrapPos(rightSize.x - 6.0f);
                ImGui::TextDisabled("%s", meta.desc.c_str());
                ImGui::PopTextWrapPos();
            }

            // วางแถว +/-, ราคารวม, และปุ่มซื้อเลยอิงจากด้านล่างขึ้นมา ไม่ทับกันแน่นอน
            float btnH = 26.0f;
            float btnY = rightSize.y - btnH - 4.0f;
            float totY = btnY - 20.0f;
            float qtyY = totY - 26.0f;

            float qtyRowW = 96.0f;
            ImGui::SetCursorPos(ImVec2((rightSize.x - qtyRowW) * 0.5f, qtyY));
            if (ImGui::Button("-", ImVec2(26.0f, 22.0f)) && g_ShopBuyQty > 1) g_ShopBuyQty--;
            ImGui::SameLine();
            char qTxt[16];
            snprintf(qTxt, sizeof(qTxt), " %d ", g_ShopBuyQty);
            ImGui::Text("%s", qTxt);
            ImGui::SameLine();
            if (ImGui::Button("+", ImVec2(26.0f, 22.0f)) && g_ShopBuyQty < 100) g_ShopBuyQty++;

            int totalCost = selItem.price * g_ShopBuyQty;
            char totBuf[48];
            snprintf(totBuf, sizeof(totBuf), "รวม: $%d", totalCost);
            ImVec2 tSz = ImGui::CalcTextSize(totBuf);
            ImGui::SetCursorPos(ImVec2((rightSize.x - tSz.x) * 0.5f, totY));
            ImGui::TextColored(
                (shopCopy.playerCash >= totalCost) ? ImVec4(0.204f, 0.827f, 0.600f, 1.0f) : ImVec4(0.937f, 0.267f, 0.267f, 1.0f),
                "%s", totBuf);

            ImGui::SetCursorPos(ImVec2(4.0f, btnY));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 0.90f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.204f, 0.827f, 0.600f, 1.0f));
            if (ImGui::Button("ซื้อเลย", ImVec2(rightSize.x - 8.0f, btnH)))
            {
                g_ShopOpen = false;
                SendShopBuy(shopCopy.shopId, selItem.itemId, static_cast<uint16_t>(g_ShopBuyQty));
                SendShopClose();
            }
            ImGui::PopStyleColor(2);
        }
        else
        {
            const char* hint = "คลิกเลือกสินค้าด้านซ้าย";
            ImVec2 hSz = ImGui::CalcTextSize(hint);
            ImGui::SetCursorPos(ImVec2((rightSize.x - hSz.x) * 0.5f, rightSize.y * 0.45f));
            ImGui::TextDisabled("%s", hint);
        }

        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static void RenderAuthUI()
{
    if (!g_AuthOpen) return;

    AuthState authCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        authCopy = g_Auth;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_AuthAnim += (1.0f - g_AuthAnim) * (std::min)(1.0f, dt * 12.0f);
    if (g_AuthAnim > 0.995f) g_AuthAnim = 1.0f;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    float baseW = vp->Size.x * 0.58f;
    if (baseW < 640.0f) baseW = 640.0f;
    if (baseW > 840.0f) baseW = 840.0f;
    float w = baseW * (0.94f + 0.06f * g_AuthAnim);
    float h = w * (590.0f / 1146.0f);

    ImVec2 winPos(center.x - w * 0.5f, center.y - h * 0.5f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_AuthSessionId + 20000);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_AuthAnim);
    if (ImGui::Begin("##VanfestaAuth", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_AuthAnim);

        if (g_AuthBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_AuthBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(14, 22, 27, static_cast<int>(240 * g_AuthAnim)), 12.0f);
            dl->AddRect(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(160 * g_AuthAnim)), 12.0f, 0, 1.5f);
        }

        // กรอบขวาของ auth_bg.png (X=540..1090, Y=57..539 จาก 1146x590)
        ImVec2 rightPos(p0.x + w * (574.0f / 1146.0f), p0.y + h * (68.0f / 590.0f));
        ImVec2 rightSize(w * (484.0f / 1146.0f), h * (454.0f / 590.0f));
        ImGui::SetCursorScreenPos(rightPos);
        ImGui::BeginChild("##AuthForm", rightSize, false, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);

        ImDrawList* fdl = ImGui::GetWindowDrawList();
        bool isLogin = (authCopy.mode != 0);

        // หัวข้อใหญ่ + แถบชื่อตัวละครแบบการ์ดมรกต
        ImGui::SetWindowFontScale(1.18f);
        ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), isLogin ? "เข้าสู่ระบบ" : "สมัครสมาชิกใหม่");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine();
        ImGui::TextDisabled("| VANFESTA LEGACY");

        ImVec2 badge0 = ImGui::GetCursorScreenPos();
        ImVec2 badge1(badge0.x + rightSize.x - 6.0f, badge0.y + 28.0f);
        fdl->AddRectFilled(badge0, badge1, IM_COL32(16, 28, 36, static_cast<int>(220 * g_AuthAnim)), 7.0f);
        fdl->AddRect(badge0, badge1, IM_COL32(52, 211, 153, static_cast<int>(90 * g_AuthAnim)), 7.0f, 0, 1.0f);
        ImGui::SetCursorScreenPos(ImVec2(badge0.x + 10.0f, badge0.y + 5.0f));
        ImGui::TextColored(ImVec4(0.580f, 0.639f, 0.722f, 1.0f), "ตัวละคร:");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.941f, 0.961f, 0.976f, 1.0f), "%s", authCopy.username.c_str());
        ImGui::SetCursorScreenPos(ImVec2(badge0.x, badge1.y + 6.0f));

        // กล่องแจ้งเตือน Error สวยๆ (ถ้ามี)
        const char* showErr = (g_AuthLocalErr[0] != '\0') ? g_AuthLocalErr : authCopy.errMsg.c_str();
        if (showErr[0] != '\0')
        {
            ImVec2 e0 = ImGui::GetCursorScreenPos();
            ImVec2 e1(e0.x + rightSize.x - 6.0f, e0.y + 26.0f);
            fdl->AddRectFilled(e0, e1, IM_COL32(69, 18, 26, static_cast<int>(225 * g_AuthAnim)), 6.0f);
            fdl->AddRect(e0, e1, IM_COL32(239, 68, 68, static_cast<int>(180 * g_AuthAnim)), 6.0f, 0, 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(e0.x + 10.0f, e0.y + 4.0f));
            ImGui::TextColored(ImVec4(0.988f, 0.647f, 0.647f, 1.0f), "%s", showErr);
            ImGui::SetCursorScreenPos(ImVec2(e0.x, e1.y + 6.0f));
        }

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, isLogin ? ImVec2(12.0f, 9.0f) : ImVec2(10.0f, 6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.067f, 0.114f, 0.145f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.204f, 0.827f, 0.600f, 0.40f));

        if (isLogin)
        {
            ImGui::TextColored(ImVec4(0.796f, 0.835f, 0.882f, 1.0f), "รหัสผ่าน");
            ImGui::SetNextItemWidth(rightSize.x - 6.0f);
            bool submitEnter = ImGui::InputTextWithHint("##loginpass", "กรอกรหัสผ่านของคุณ...", g_AuthPassBuf, sizeof(g_AuthPassBuf),
                ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);

            ImGui::Dummy(ImVec2(0.0f, 8.0f));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 0.94f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.204f, 0.827f, 0.600f, 1.0f));
            bool clickedLogin = ImGui::Button("เข้าสู่ระบบ", ImVec2(rightSize.x - 6.0f, 38.0f));
            ImGui::PopStyleColor(2);

            if (submitEnter || clickedLogin)
            {
                g_AuthLocalErr[0] = '\0';
                SendAuthLogin(g_AuthPassBuf);
            }

            float nextY = (std::max)(ImGui::GetCursorPosY() + 8.0f, rightSize.y - 34.0f);
            ImGui::SetCursorPosY(nextY);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.176f, 0.216f, 0.85f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.20f, 0.22f, 0.90f));
            if (ImGui::Button("ออกเกม", ImVec2(rightSize.x - 6.0f, 30.0f)))
            {
                SendAuthQuit();
            }
            ImGui::PopStyleColor(2);
        }
        else
        {
            ImGui::TextColored(ImVec4(0.796f, 0.835f, 0.882f, 1.0f), "ตั้งรหัสผ่านใหม่ (4 - 32 ตัวอักษร)");
            ImGui::SetNextItemWidth(rightSize.x - 6.0f);
            ImGui::InputTextWithHint("##regpass1", "กรอกรหัสผ่านใหม่...", g_AuthPassBuf, sizeof(g_AuthPassBuf), ImGuiInputTextFlags_Password);

            ImGui::TextColored(ImVec4(0.796f, 0.835f, 0.882f, 1.0f), "ยืนยันรหัสผ่านอีกครั้ง");
            ImGui::SetNextItemWidth(rightSize.x - 6.0f);
            ImGui::InputTextWithHint("##regpass2", "กรอกรหัสผ่านอีกครั้ง...", g_AuthPass2Buf, sizeof(g_AuthPass2Buf), ImGuiInputTextFlags_Password);

            ImGui::TextColored(ImVec4(0.796f, 0.835f, 0.882f, 1.0f), "เพศตัวละคร");
            float halfW = (rightSize.x - 14.0f) * 0.5f;
            ImGui::PushStyleColor(ImGuiCol_Button, (g_AuthGender == 1) ? ImVec4(0.055f, 0.647f, 0.914f, 0.90f) : ImVec4(0.118f, 0.176f, 0.216f, 1.0f));
            if (ImGui::Button("เพศชาย", ImVec2(halfW, 28.0f))) g_AuthGender = 1;
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, (g_AuthGender == 2) ? ImVec4(0.925f, 0.282f, 0.600f, 0.90f) : ImVec4(0.118f, 0.176f, 0.216f, 1.0f));
            if (ImGui::Button("เพศหญิง", ImVec2(halfW, 28.0f))) g_AuthGender = 2;
            ImGui::PopStyleColor();

            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            float regW = (rightSize.x - 14.0f) * 0.68f;
            float quitW = (rightSize.x - 14.0f) - regW;
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 0.94f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.204f, 0.827f, 0.600f, 1.0f));
            if (ImGui::Button("สมัครสมาชิก", ImVec2(regW, 32.0f)))
            {
                size_t len1 = strlen(g_AuthPassBuf);
                if (len1 < 4 || len1 > 32)
                {
                    snprintf(g_AuthLocalErr, sizeof(g_AuthLocalErr), "รหัสผ่านต้องมีความยาว 4 - 32 ตัวอักษร");
                }
                else if (strcmp(g_AuthPassBuf, g_AuthPass2Buf) != 0)
                {
                    snprintf(g_AuthLocalErr, sizeof(g_AuthLocalErr), "รหัสผ่านทั้งสองช่องไม่ตรงกัน");
                }
                else
                {
                    g_AuthLocalErr[0] = '\0';
                    SendAuthRegister(static_cast<uint8_t>(g_AuthGender), g_AuthPassBuf);
                }
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.176f, 0.216f, 0.85f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.20f, 0.22f, 0.90f));
            if (ImGui::Button("ออกเกม", ImVec2(quitW, 32.0f)))
            {
                SendAuthQuit();
            }
            ImGui::PopStyleColor(2);
        }

        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);

        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static void RenderAtmUI()
{
    if (!g_AtmOpen) return;

    AtmState atmCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        atmCopy = g_Atm;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_AtmAnim += (1.0f - g_AtmAnim) * (std::min)(1.0f, dt * 14.0f);
    if (g_AtmAnim > 0.995f) g_AtmAnim = 1.0f;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    float baseW = vp->Size.x * 0.56f;
    if (baseW < 620.0f) baseW = 620.0f;
    if (baseW > 820.0f) baseW = 820.0f;
    float w = baseW * (0.94f + 0.06f * g_AtmAnim);
    float h = w * (640.0f / 1100.0f);

    ImVec2 winPos(center.x - w * 0.5f, center.y - h * 0.5f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_AtmSessionId + 30000);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_AtmAnim);
    if (ImGui::Begin("##VanfestaAtm", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_AtmAnim);

        if (g_AtmBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_AtmBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(13, 22, 29, static_cast<int>(242 * g_AtmAnim)), 16.0f);
            dl->AddRect(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(180 * g_AtmAnim)), 16.0f, 0, 1.5f);
        }

        // 1. Header Text & Close Button (อิงสัดส่วน atm_bg.png 1100x640)
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (168.0f / 1100.0f), p0.y + h * (40.0f / 640.0f)));
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(1.22f);
        ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "ATM BANKING");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextDisabled("ระบบธนาคารออนไลน์ | VANFESTA LEGACY");
        ImGui::EndGroup();

        ImVec2 closePos(p0.x + w * (1016.0f / 1100.0f), p0.y + h * (50.0f / 640.0f));
        ImVec2 closeSz(w * (40.0f / 1100.0f), h * (40.0f / 640.0f));
        ImGui::SetCursorScreenPos(closePos);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.176f, 0.216f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.20f, 0.22f, 0.92f));
        if (ImGui::Button("X", closeSz))
        {
            g_AtmOpen = false;
            SendAtmClose();
        }
        ImGui::PopStyleColor(2);

        // 2. Left Card (x=46..410, y=146..594)
        ImVec2 leftPos(p0.x + w * (62.0f / 1100.0f), p0.y + h * (166.0f / 640.0f));
        ImVec2 leftSize(w * (332.0f / 1100.0f), h * (410.0f / 640.0f));
        ImGui::SetCursorScreenPos(leftPos);
        ImGui::BeginChild("##AtmLeft", leftSize, false, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        {
            ImDrawList* ldl = ImGui::GetWindowDrawList();
            float cw = leftSize.x - 4.0f;

            ImGui::TextColored(ImVec4(0.580f, 0.639f, 0.722f, 1.0f), "ข้อมูลบัญชีผู้ใช้งาน");
            ImGui::Dummy(ImVec2(0.0f, 2.0f));

            // Badge ชื่อบัญชี
            ImVec2 b0 = ImGui::GetCursorScreenPos();
            ImVec2 b1(b0.x + cw, b0.y + 38.0f);
            ldl->AddRectFilled(b0, b1, IM_COL32(16, 28, 36, static_cast<int>(220 * g_AtmAnim)), 8.0f);
            ldl->AddRect(b0, b1, IM_COL32(52, 211, 153, static_cast<int>(90 * g_AtmAnim)), 8.0f, 0, 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(b0.x + 12.0f, b0.y + 10.0f));
            ImGui::TextColored(ImVec4(0.580f, 0.639f, 0.722f, 1.0f), "บัญชี:");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.941f, 0.961f, 0.976f, 1.0f), "%s", atmCopy.username.c_str());
            ImGui::SetCursorScreenPos(ImVec2(b0.x, b1.y + 12.0f));

            // การ์ดเงินสดในตัว
            ImVec2 c0 = ImGui::GetCursorScreenPos();
            ImVec2 c1(c0.x + cw, c0.y + 68.0f);
            ldl->AddRectFilled(c0, c1, IM_COL32(15, 25, 32, static_cast<int>(220 * g_AtmAnim)), 9.0f);
            ldl->AddRect(c0, c1, IM_COL32(56, 86, 98, static_cast<int>(150 * g_AtmAnim)), 9.0f, 0, 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(c0.x + 12.0f, c0.y + 10.0f));
            ImGui::TextColored(ImVec4(0.580f, 0.639f, 0.722f, 1.0f), "เงินสดในตัว");
            ImGui::SetCursorScreenPos(ImVec2(c0.x + 12.0f, c0.y + 34.0f));
            ImGui::SetWindowFontScale(1.18f);
            ImGui::TextColored(ImVec4(0.941f, 0.961f, 0.976f, 1.0f), "$%d", atmCopy.cash);
            ImGui::SetWindowFontScale(1.0f);
            ImGui::SetCursorScreenPos(ImVec2(c0.x, c1.y + 12.0f));

            // การ์ดยอดเงินในธนาคาร (ไฮไลต์มรกต)
            ImVec2 k0 = ImGui::GetCursorScreenPos();
            ImVec2 k1(k0.x + cw, k0.y + 76.0f);
            ldl->AddRectFilled(k0, k1, IM_COL32(13, 36, 33, static_cast<int>(225 * g_AtmAnim)), 9.0f);
            ldl->AddRect(k0, k1, IM_COL32(52, 211, 153, static_cast<int>(170 * g_AtmAnim)), 9.0f, 0, 1.2f);
            ImGui::SetCursorScreenPos(ImVec2(k0.x + 12.0f, k0.y + 10.0f));
            ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.72f, 1.0f), "ยอดเงินในธนาคาร");
            ImGui::SetCursorScreenPos(ImVec2(k0.x + 12.0f, k0.y + 36.0f));
            ImGui::SetWindowFontScale(1.28f);
            ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "$%d", atmCopy.bank);
            ImGui::SetWindowFontScale(1.0f);

            ImGui::SetCursorPosY(leftSize.y - 26.0f);
            ImGui::TextDisabled("ฝาก / ถอน / โอน ฟรีค่าธรรมเนียม 0%%");
        }
        ImGui::EndChild();

        // 3. Right Action Card (x=430..1054, y=146..594)
        ImVec2 rightPos(p0.x + w * (452.0f / 1100.0f), p0.y + h * (166.0f / 640.0f));
        ImVec2 rightSize(w * (580.0f / 1100.0f), h * (410.0f / 640.0f));
        ImGui::SetCursorScreenPos(rightPos);
        ImGui::BeginChild("##AtmRight", rightSize, false, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        {
            ImDrawList* rdl = ImGui::GetWindowDrawList();
            float rw = rightSize.x - 6.0f;

            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 8.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.067f, 0.114f, 0.145f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.204f, 0.827f, 0.600f, 0.40f));

            // 3 แท็บ: ฝากเงิน / ถอนเงิน / โอนเงิน
            float tabW = (rw - 16.0f) / 3.0f;
            const char* tabNames[3] = { "ฝากเงิน", "ถอนเงิน", "โอนเงิน" };
            for (int t = 0; t < 3; ++t)
            {
                if (t > 0) ImGui::SameLine();
                bool active = (g_AtmTab == t);
                ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4(0.063f, 0.725f, 0.506f, 0.95f) : ImVec4(0.118f, 0.176f, 0.216f, 0.90f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? ImVec4(0.204f, 0.827f, 0.600f, 1.0f) : ImVec4(0.18f, 0.26f, 0.32f, 1.0f));
                if (ImGui::Button(tabNames[t], ImVec2(tabW, 34.0f)))
                {
                    g_AtmTab = t;
                    std::lock_guard<std::mutex> lk(g_InvMutex);
                    g_Atm.statusMsg.clear();
                }
                ImGui::PopStyleColor(2);
            }

            ImGui::Dummy(ImVec2(0.0f, 6.0f));

            if (!atmCopy.statusMsg.empty())
            {
                ImVec2 s0 = ImGui::GetCursorScreenPos();
                ImVec2 s1(s0.x + rw, s0.y + 30.0f);
                ImU32 sBg  = atmCopy.statusOk ? IM_COL32(16, 62, 48, static_cast<int>(220 * g_AtmAnim)) : IM_COL32(69, 18, 26, static_cast<int>(220 * g_AtmAnim));
                ImU32 sRim = atmCopy.statusOk ? IM_COL32(52, 211, 153, static_cast<int>(180 * g_AtmAnim)) : IM_COL32(239, 68, 68, static_cast<int>(180 * g_AtmAnim));
                ImVec4 sTxt = atmCopy.statusOk ? ImVec4(0.45f, 0.95f, 0.75f, 1.0f) : ImVec4(0.988f, 0.647f, 0.647f, 1.0f);
                rdl->AddRectFilled(s0, s1, sBg, 7.0f);
                rdl->AddRect(s0, s1, sRim, 7.0f, 0, 1.0f);
                ImGui::SetCursorScreenPos(ImVec2(s0.x + 12.0f, s0.y + 6.0f));
                ImGui::TextColored(sTxt, "%s", atmCopy.statusMsg.c_str());
                ImGui::SetCursorScreenPos(ImVec2(s0.x, s1.y + 8.0f));
            }

            if (g_AtmTab == 2)
            {
                ImGui::TextColored(ImVec4(0.796f, 0.835f, 0.882f, 1.0f), "ไอดีผู้เล่นปลายทาง (Player ID)");
                ImGui::SetNextItemWidth(rw);
                ImGui::InputTextWithHint("##atm_target", "กรอก ID ผู้รับ...", g_AtmTargetBuf, sizeof(g_AtmTargetBuf), ImGuiInputTextFlags_CharsDecimal);
                ImGui::Dummy(ImVec2(0.0f, 4.0f));
            }

            ImGui::TextColored(ImVec4(0.796f, 0.835f, 0.882f, 1.0f), "จำนวนเงิน ($)");
            ImGui::SetNextItemWidth(rw);
            ImGui::InputTextWithHint("##atm_amt", "กรอกจำนวนเงิน...", g_AtmAmtBuf, sizeof(g_AtmAmtBuf), ImGuiInputTextFlags_CharsDecimal);

            ImGui::Dummy(ImVec2(0.0f, 6.0f));
            float qW = (rw - 24.0f) / 4.0f;
            const int quickVals[3] = { 1000, 5000, 10000 };
            const char* quickLabels[3] = { "$1,000", "$5,000", "$10,000" };
            for (int q = 0; q < 3; ++q)
            {
                if (q > 0) ImGui::SameLine();
                if (ImGui::Button(quickLabels[q], ImVec2(qW, 30.0f)))
                {
                    snprintf(g_AtmAmtBuf, sizeof(g_AtmAmtBuf), "%d", quickVals[q]);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("ทั้งหมด", ImVec2(qW, 30.0f)))
            {
                int32_t allAmt = (g_AtmTab == 0) ? atmCopy.cash : atmCopy.bank;
                if (allAmt < 0) allAmt = 0;
                snprintf(g_AtmAmtBuf, sizeof(g_AtmAmtBuf), "%d", allAmt);
            }

            ImGui::SetCursorPosY(rightSize.y - 42.0f);
            const char* confirmLabel = (g_AtmTab == 0) ? "ยืนยันฝากเงิน" : ((g_AtmTab == 1) ? "ยืนยันถอนเงิน" : "ยืนยันโอนเงิน");
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.204f, 0.827f, 0.600f, 1.0f));
            if (ImGui::Button(confirmLabel, ImVec2(rw, 40.0f)))
            {
                int32_t amt = atoi(g_AtmAmtBuf);
                if (amt <= 0)
                {
                    std::lock_guard<std::mutex> lk(g_InvMutex);
                    g_Atm.statusOk = false;
                    g_Atm.statusMsg = "กรุณาระบุจำนวนเงินที่มากกว่า 0";
                }
                else if (g_AtmTab == 0)
                {
                    SendAtmDeposit(amt);
                }
                else if (g_AtmTab == 1)
                {
                    SendAtmWithdraw(amt);
                }
                else
                {
                    if (g_AtmTargetBuf[0] == '\0')
                    {
                        std::lock_guard<std::mutex> lk(g_InvMutex);
                        g_Atm.statusOk = false;
                        g_Atm.statusMsg = "กรุณากรอกไอดีผู้เล่นปลายทาง";
                    }
                    else
                    {
                        SendAtmTransfer(atoi(g_AtmTargetBuf), amt);
                    }
                }
            }
            ImGui::PopStyleColor(2);

            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static const char* GetGarageVehName(uint16_t model)
{
    static const char* kNames[] = {
        "Landstalker","Bravura","Buffalo","Linerunner","Perennial","Sentinel","Dumper","Firetruck","Trashmaster",
        "Stretch","Manana","Infernus","Voodoo","Pony","Mule","Cheetah","Ambulance","Leviathan","Moonbeam",
        "Esperanto","Taxi","Washington","Bobcat","Mr Whoopee","BF Injection","Hunter","Premier","Enforcer",
        "Securicar","Banshee","Predator","Bus","Rhino","Barracks","Hotknife","Trailer","Previon","Coach",
        "Cabbie","Stallion","Rumpo","RC Bandit","Romero","Packer","Monster","Admiral","Squalo","Seasparrow",
        "Pizzaboy","Tram","Trailer 2","Turismo","Speeder","Reefer","Tropic","Flatbed","Yankee","Caddy",
        "Solair","Berkley's RC","Skimmer","PCJ-600","Faggio","Freeway","RC Baron","RC Raider","Glendale",
        "Oceanic","Sanchez","Sparrow","Patriot","Quad","Coastguard","Dinghy","Hermes","Sabre","Rustler",
        "ZR-350","Walton","Regina","Comet","BMX","Burrito","Camper","Marquis","Baggage","Dozer","Maverick",
        "News Chopper","Rancher","FBI Rancher","Virgo","Greenwood","Jetmax","Hotring","Sandking","Blista Compact",
        "Police Mav","Boxville","Benson","Mesa","RC Goblin","Hotring A","Hotring B","Bloodring","Rancher",
        "Super GT","Elegant","Journey","Bike","Mountain Bike","Beagle","Cropdust","Stunt","Tanker","Roadtrain",
        "Nebula","Majestic","Buccaneer","Shamal","Hydra","FCR-900","NRG-500","HPV1000","Cement","Tow Truck",
        "Fortune","Cadrona","FBI Truck","Willard","Forklift","Tractor","Combine","Feltzer","Remington","Slamvan",
        "Blade","Freight","Streak","Vortex","Vincent","Bullet","Clover","Sadler","Firetruck LA","Hustler",
        "Intruder","Primo","Cargobob","Tampa","Sunrise","Merit","Utility","Nevada","Yosemite","Windsor",
        "Monster A","Monster B","Uranus","Jester","Sultan","Stratum","Elegy","Raindance","RC Tiger","Flash",
        "Tahoma","Savanna","Bandito","Freight Flat","Streak Car","Kart","Mower","Duneride","Sweeper","Broadway",
        "Tornado","AT-400","DFT-30","Huntley","Stafford","BF-400","Newsvan","Tug","Trailer 3","Emperor",
        "Wayfarer","Euros","Hotdog","Club","Freight Car","Trailer 3","Andromada","Dodo","RC Cam","Launch",
        "LSPD Car","SFPD Car","LVPD Car","Ranger","Picador","SWAT Van","Alpha","Phoenix","Glendale","Sadler",
        "Luggage A","Luggage B","Stair Trl","Boxville","Farm Plow","Utility Trl"
    };
    if (model >= 400 && model <= 611) return kNames[model - 400];
    return "Vehicle";
}

static void RenderGarageUI()
{
    if (!g_GarageOpen) return;

    GarageState grCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        grCopy = g_Garage;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_GarageAnim += (1.0f - g_GarageAnim) * (std::min)(1.0f, dt * 13.0f);
    if (g_GarageAnim > 0.995f) g_GarageAnim = 1.0f;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    float baseW = vp->Size.x * 0.56f;
    if (baseW < 620.0f) baseW = 620.0f;
    if (baseW > 840.0f) baseW = 840.0f;
    float w = baseW * (0.94f + 0.06f * g_GarageAnim);
    float h = w * (640.0f / 1100.0f);

    ImVec2 winPos(center.x - w * 0.5f, center.y - h * 0.5f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_GarageSessionId + 40000);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_GarageAnim);
    if (ImGui::Begin("##VanfestaGarage", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_GarageAnim);

        if (g_GarageBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_GarageBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(10, 18, 24, static_cast<int>(240 * g_GarageAnim)), 16.0f);
            dl->AddRect(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(190 * g_GarageAnim)), 16.0f, 0, 2.0f);
        }

        // Header text (พ้นโลโก้ซ้ายจาก garage_bg.png 1100x640)
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (146.0f / 1100.0f), p0.y + h * (46.0f / 640.0f)));
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(1.22f);
        ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "VANFESTA GARAGE");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextDisabled("%s  |  เลือกรถของคุณเพื่อเบิกใช้งาน", grCopy.garageName.c_str());
        ImGui::EndGroup();

        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (1014.0f / 1100.0f), p0.y + h * (52.0f / 640.0f)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.176f, 0.216f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.20f, 0.22f, 0.92f));
        if (ImGui::Button("X", ImVec2(w * (40.0f / 1100.0f), h * (40.0f / 640.0f))))
        {
            g_GarageOpen = false;
            SendGarageClose();
        }
        ImGui::PopStyleColor(2);

        // Left Panel: Vehicle List (32..552, 142..604)
        ImVec2 listPos(p0.x + w * (46.0f / 1100.0f), p0.y + h * (158.0f / 640.0f));
        ImVec2 listSz(w * (492.0f / 1100.0f), h * (432.0f / 640.0f));
        ImGui::SetCursorScreenPos(listPos);
        ImGui::BeginChild("##GarageList", listSz, false, ImGuiWindowFlags_NoBackground);
        if (grCopy.vehicles.empty())
        {
            ImGui::TextDisabled("คุณยังไม่มีรถในโรงรถนี้");
        }
        else
        {
            for (int i = 0; i < static_cast<int>(grCopy.vehicles.size()); ++i)
            {
                const auto& v = grCopy.vehicles[i];
                bool sel = (g_GarageSelIdx == i);
                ImGui::PushID(i);
                ImVec2 c0 = ImGui::GetCursorScreenPos();
                ImVec2 c1(c0.x + listSz.x - 10.0f, c0.y + 56.0f);
                if (ImGui::InvisibleButton("##vrow", ImVec2(listSz.x - 10.0f, 56.0f)))
                {
                    g_GarageSelIdx = i;
                }
                ImDrawList* ldl = ImGui::GetWindowDrawList();
                ldl->AddRectFilled(c0, c1, sel ? IM_COL32(20, 62, 52, 225) : IM_COL32(16, 28, 36, 200), 8.0f);
                ldl->AddRect(c0, c1, sel ? IM_COL32(52, 211, 153, 240) : IM_COL32(45, 70, 82, 160), 8.0f, 0, sel ? 1.8f : 1.0f);

                ldl->AddText(ImVec2(c0.x + 12.0f, c0.y + 8.0f), IM_COL32(240, 253, 244, 255), GetGarageVehName(v.model));
                char sub[64];
                snprintf(sub, sizeof(sub), "ทะเบียน: %s  |  น้ำมัน: %d%%", v.plate.c_str(), v.fuel);
                ldl->AddText(ImVec2(c0.x + 12.0f, c0.y + 30.0f), IM_COL32(148, 163, 184, 255), sub);

                const char* stStr = v.stored ? "อยู่ในโรงรถ" : "เบิกออกแล้ว";
                ImU32 stCol = v.stored ? IM_COL32(52, 211, 153, 255) : IM_COL32(250, 204, 21, 255);
                ImVec2 stSz = ImGui::CalcTextSize(stStr);
                ldl->AddText(ImVec2(c1.x - stSz.x - 12.0f, c0.y + 19.0f), stCol, stStr);

                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        // Right Panel: Vehicle Image Showcase + Stats + Withdraw (592..1046, 164..584)
        ImVec2 rightPos(p0.x + w * (592.0f / 1100.0f), p0.y + h * (164.0f / 640.0f));
        ImVec2 rightSz(w * (454.0f / 1100.0f), h * (420.0f / 640.0f));
        ImGui::SetCursorScreenPos(rightPos);
        ImGui::BeginChild("##GarageRight", rightSz, false, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        if (g_GarageSelIdx >= 0 && g_GarageSelIdx < static_cast<int>(grCopy.vehicles.size()))
        {
            const auto& v = grCopy.vehicles[g_GarageSelIdx];
            float boxH = h * (210.0f / 640.0f);
            ImVec2 s0 = ImGui::GetCursorScreenPos();
            ImVec2 s1(s0.x + rightSz.x, s0.y + boxH);
            ImDrawList* rdl = ImGui::GetWindowDrawList();

            std::string vehImgKey = "VanfestaInv\\icons\\vehicles\\" + std::to_string(v.model) + ".png";
            IDirect3DTexture9* vehTex = GetOrLoadIcon(vehImgKey);
            if (!vehTex)
            {
                vehTex = GetOrLoadIcon(std::to_string(v.model) + ".png");
            }
            if (vehTex)
            {
                float pad = 12.0f;
                rdl->AddImage((ImTextureID)(intptr_t)vehTex,
                    ImVec2(s0.x + pad, s0.y + pad), ImVec2(s1.x - pad, s1.y - pad),
                    ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
            }
            else
            {
                // Sleek vector car silhouette fallback when vehicles/<model>.png isn't provided
                float cx = (s0.x + s1.x) * 0.5f;
                float cy = (s0.y + s1.y) * 0.5f + 6.0f;
                float cw = rightSz.x * 0.52f;
                float ch = boxH * 0.34f;
                rdl->AddCircleFilled(ImVec2(cx, cy), cw * 0.42f, IM_COL32(16, 185, 129, 28));
                // Car body
                rdl->AddRectFilled(ImVec2(cx - cw * 0.5f, cy - ch * 0.25f), ImVec2(cx + cw * 0.5f, cy + ch * 0.45f), IM_COL32(28, 46, 56, 235), 10.0f);
                rdl->AddRect(ImVec2(cx - cw * 0.5f, cy - ch * 0.25f), ImVec2(cx + cw * 0.5f, cy + ch * 0.45f), IM_COL32(52, 211, 153, 210), 10.0f, 0, 1.8f);
                // Cabin
                ImVec2 cab[4] = {
                    ImVec2(cx - cw * 0.26f, cy - ch * 0.72f),
                    ImVec2(cx + cw * 0.18f, cy - ch * 0.72f),
                    ImVec2(cx + cw * 0.34f, cy - ch * 0.24f),
                    ImVec2(cx - cw * 0.36f, cy - ch * 0.24f)
                };
                rdl->AddConvexPolyFilled(cab, 4, IM_COL32(16, 185, 129, 95));
                // Wheels
                rdl->AddCircleFilled(ImVec2(cx - cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(12, 18, 22, 255));
                rdl->AddCircle(ImVec2(cx - cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(52, 211, 153, 230), 20, 2.0f);
                rdl->AddCircleFilled(ImVec2(cx + cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(12, 18, 22, 255));
                rdl->AddCircle(ImVec2(cx + cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(52, 211, 153, 230), 20, 2.0f);
                // Headlight glow
                rdl->AddCircleFilled(ImVec2(cx + cw * 0.46f, cy + ch * 0.05f), 4.5f, IM_COL32(250, 204, 21, 240));
            }

            char badge[32];
            snprintf(badge, sizeof(badge), "MODEL #%u", v.model);
            rdl->AddText(ImVec2(s0.x + 12.0f, s0.y + 10.0f), IM_COL32(52, 211, 153, 230), badge);

            ImGui::SetCursorScreenPos(ImVec2(s0.x, s1.y + 14.0f));
            ImGui::SetWindowFontScale(1.18f);
            ImGui::TextColored(ImVec4(0.94f, 0.98f, 0.96f, 1.0f), "%s", GetGarageVehName(v.model));
            ImGui::SetWindowFontScale(1.0f);
            ImGui::TextColored(ImVec4(0.58f, 0.68f, 0.74f, 1.0f), "ป้ายทะเบียน: %s", v.plate.c_str());
            ImGui::Spacing();

            // HP & Fuel progress bars
            ImGui::Text("สภาพรถ: %d%%", v.hpPct);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.204f, 0.827f, 0.600f, 1.0f));
            ImGui::ProgressBar(v.hpPct / 100.0f, ImVec2(rightSz.x - 4.0f, 10.0f), "");
            ImGui::PopStyleColor();

            ImGui::Text("น้ำมัน: %d%%", v.fuel);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.980f, 0.800f, 0.080f, 1.0f));
            ImGui::ProgressBar(v.fuel / 100.0f, ImVec2(rightSz.x - 4.0f, 10.0f), "");
            ImGui::PopStyleColor();

            ImGui::Spacing();
            if (v.stored)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 0.96f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.204f, 0.827f, 0.600f, 1.0f));
                if (ImGui::Button("เบิกรถออกจากโรงรถ", ImVec2(rightSz.x - 4.0f, 44.0f)))
                {
                    g_GarageOpen = false;
                    SendGarageWithdraw(v.vehDbId);
                }
                ImGui::PopStyleColor(2);
            }
            else
            {
                ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.08f, 1.0f), "รถคันนี้ถูกเบิกออกไปแล้ว (นำไปเก็บที่จุดเก็บรถ)");
            }
        }
        else
        {
            ImGui::TextDisabled("เลือกรถทางซ้ายเพื่อดูรายละเอียด");
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static void RenderDealerUI()
{
    if (!g_DealerOpen) return;

    DealerState dlCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        dlCopy = g_Dealer;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_DealerAnim += (1.0f - g_DealerAnim) * (std::min)(1.0f, dt * 13.0f);
    if (g_DealerAnim > 0.995f) g_DealerAnim = 1.0f;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    float baseW = vp->Size.x * 0.56f;
    if (baseW < 620.0f) baseW = 620.0f;
    if (baseW > 840.0f) baseW = 840.0f;
    float w = baseW * (0.94f + 0.06f * g_DealerAnim);
    float h = w * (640.0f / 1100.0f);

    ImVec2 winPos(center.x - w * 0.5f, center.y - h * 0.5f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_DealerSessionId + 50000);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_DealerAnim);
    if (ImGui::Begin("##VanfestaDealer", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_DealerAnim);

        if (g_DealerBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_DealerBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(11, 18, 25, static_cast<int>(242 * g_DealerAnim)), 16.0f);
            dl->AddRect(p0, p1, IM_COL32(250, 204, 21, static_cast<int>(190 * g_DealerAnim)), 16.0f, 0, 2.0f);
        }

        // Header
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (146.0f / 1100.0f), p0.y + h * (44.0f / 640.0f)));
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(1.22f);
        ImGui::TextColored(ImVec4(0.980f, 0.800f, 0.080f, 1.0f), "VANFESTA DEALERSHIP");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextDisabled("%s  |  เงินสด: $%d", dlCopy.dealerName.c_str(), dlCopy.playerCash);
        ImGui::EndGroup();

        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (1014.0f / 1100.0f), p0.y + h * (52.0f / 640.0f)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.176f, 0.216f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.20f, 0.22f, 0.92f));
        if (ImGui::Button("X", ImVec2(w * (40.0f / 1100.0f), h * (40.0f / 640.0f))))
        {
            g_DealerOpen = false;
            SendDealerClose();
        }
        ImGui::PopStyleColor(2);

        // Left Panel: Vehicles for sale
        ImVec2 listPos(p0.x + w * (46.0f / 1100.0f), p0.y + h * (158.0f / 640.0f));
        ImVec2 listSz(w * (492.0f / 1100.0f), h * (432.0f / 640.0f));
        ImGui::SetCursorScreenPos(listPos);
        ImGui::BeginChild("##DealerList", listSz, false, ImGuiWindowFlags_NoBackground);
        if (dlCopy.vehicles.empty())
        {
            ImGui::TextDisabled("ยังไม่มีรถวางขายในโชว์รูมนี้");
        }
        else
        {
            for (int i = 0; i < static_cast<int>(dlCopy.vehicles.size()); ++i)
            {
                const auto& v = dlCopy.vehicles[i];
                bool sel = (g_DealerSelIdx == i);
                ImGui::PushID(i);
                ImVec2 c0 = ImGui::GetCursorScreenPos();
                ImVec2 c1(c0.x + listSz.x - 10.0f, c0.y + 52.0f);
                if (ImGui::InvisibleButton("##drow", ImVec2(listSz.x - 10.0f, 52.0f)))
                {
                    g_DealerSelIdx = i;
                }
                ImDrawList* ldl = ImGui::GetWindowDrawList();
                ldl->AddRectFilled(c0, c1, sel ? IM_COL32(24, 58, 48, 225) : IM_COL32(16, 28, 36, 200), 8.0f);
                ldl->AddRect(c0, c1, sel ? IM_COL32(250, 204, 21, 240) : IM_COL32(45, 70, 82, 160), 8.0f, 0, sel ? 1.8f : 1.0f);

                ldl->AddText(ImVec2(c0.x + 12.0f, c0.y + 8.0f), IM_COL32(240, 253, 244, 255), GetGarageVehName(v.model));
                char modBuf[32];
                snprintf(modBuf, sizeof(modBuf), "Model #%u", v.model);
                ldl->AddText(ImVec2(c0.x + 12.0f, c0.y + 28.0f), IM_COL32(148, 163, 184, 255), modBuf);

                char prBuf[32];
                snprintf(prBuf, sizeof(prBuf), "$%d", v.price);
                ImVec2 prSz = ImGui::CalcTextSize(prBuf);
                ldl->AddText(ImVec2(c1.x - prSz.x - 12.0f, c0.y + 17.0f), IM_COL32(52, 211, 153, 255), prBuf);

                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        // Right Panel: Vehicle Image Showcase + Color Picker + Buy
        ImVec2 rightPos(p0.x + w * (592.0f / 1100.0f), p0.y + h * (164.0f / 640.0f));
        ImVec2 rightSz(w * (454.0f / 1100.0f), h * (420.0f / 640.0f));
        ImGui::SetCursorScreenPos(rightPos);
        ImGui::BeginChild("##DealerRight", rightSz, false, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        if (g_DealerSelIdx >= 0 && g_DealerSelIdx < static_cast<int>(dlCopy.vehicles.size()))
        {
            const auto& v = dlCopy.vehicles[g_DealerSelIdx];
            float boxH = h * (205.0f / 640.0f);
            ImVec2 s0 = ImGui::GetCursorScreenPos();
            ImVec2 s1(s0.x + rightSz.x, s0.y + boxH);
            ImDrawList* rdl = ImGui::GetWindowDrawList();

            IDirect3DTexture9* vehTex = GetOrLoadIcon("VanfestaInv\\icons\\vehicles\\" + std::to_string(v.model) + ".png");
            if (!vehTex) vehTex = GetOrLoadIcon(std::to_string(v.model) + ".png");
            if (vehTex)
            {
                float pad = 12.0f;
                rdl->AddImage((ImTextureID)(intptr_t)vehTex,
                    ImVec2(s0.x + pad, s0.y + pad), ImVec2(s1.x - pad, s1.y - pad),
                    ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
            }
            else
            {
                float cx = (s0.x + s1.x) * 0.5f;
                float cy = (s0.y + s1.y) * 0.5f + 6.0f;
                float cw = rightSz.x * 0.52f;
                float ch = boxH * 0.34f;
                rdl->AddCircleFilled(ImVec2(cx, cy), cw * 0.42f, IM_COL32(250, 204, 21, 24));
                rdl->AddRectFilled(ImVec2(cx - cw * 0.5f, cy - ch * 0.25f), ImVec2(cx + cw * 0.5f, cy + ch * 0.45f), IM_COL32(28, 46, 56, 235), 10.0f);
                rdl->AddRect(ImVec2(cx - cw * 0.5f, cy - ch * 0.25f), ImVec2(cx + cw * 0.5f, cy + ch * 0.45f), IM_COL32(250, 204, 21, 210), 10.0f, 0, 1.8f);
                rdl->AddCircleFilled(ImVec2(cx - cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(12, 18, 22, 255));
                rdl->AddCircle(ImVec2(cx - cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(52, 211, 153, 230), 20, 2.0f);
                rdl->AddCircleFilled(ImVec2(cx + cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(12, 18, 22, 255));
                rdl->AddCircle(ImVec2(cx + cw * 0.30f, cy + ch * 0.48f), ch * 0.34f, IM_COL32(52, 211, 153, 230), 20, 2.0f);
            }

            char badge[32];
            snprintf(badge, sizeof(badge), "MODEL #%u", v.model);
            rdl->AddText(ImVec2(s0.x + 12.0f, s0.y + 10.0f), IM_COL32(250, 204, 21, 230), badge);

            ImGui::SetCursorScreenPos(ImVec2(s0.x, s1.y + 12.0f));
            ImGui::SetWindowFontScale(1.18f);
            ImGui::TextColored(ImVec4(0.94f, 0.98f, 0.96f, 1.0f), "%s", GetGarageVehName(v.model));
            ImGui::SetWindowFontScale(1.0f);
            ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f), "ราคา: $%d", v.price);
            ImGui::Spacing();

            // Color swatches (SA-MP vehicle color IDs)
            static const uint8_t kSampCols[6] = { 1, 0, 3, 86, 79, 6 };
            static const ImVec4 kUiCols[6] = {
                ImVec4(0.95f,0.95f,0.95f,1.0f), ImVec4(0.10f,0.10f,0.12f,1.0f), ImVec4(0.82f,0.16f,0.18f,1.0f),
                ImVec4(0.12f,0.72f,0.45f,1.0f), ImVec4(0.14f,0.45f,0.88f,1.0f), ImVec4(0.95f,0.75f,0.15f,1.0f)
            };
            ImGui::Text("เลือกสีรถ:");
            for (int ci = 0; ci < 6; ++ci)
            {
                if (ci > 0) ImGui::SameLine();
                ImGui::PushID(ci + 800);
                ImGui::PushStyleColor(ImGuiCol_Button, kUiCols[ci]);
                ImGui::PushStyleColor(ImGuiCol_Border, g_DealerColorIdx == ci ? ImVec4(1,1,1,1) : ImVec4(0.3f,0.3f,0.3f,0.6f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, g_DealerColorIdx == ci ? 2.5f : 1.0f);
                if (ImGui::Button("##col", ImVec2(28.0f, 24.0f))) g_DealerColorIdx = ci;
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(2);
                ImGui::PopID();
            }

            ImGui::Spacing();
            bool canAfford = (dlCopy.playerCash >= v.price);
            if (!canAfford) ImGui::BeginDisabled();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 0.96f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.204f, 0.827f, 0.600f, 1.0f));
            if (ImGui::Button(canAfford ? "ซื้อรถเข้าการาจ" : "เงินสดไม่พอ", ImVec2(rightSz.x - 4.0f, 44.0f)))
            {
                uint8_t colId = kSampCols[g_DealerColorIdx % 6];
                g_DealerOpen = false;
                SendDealerBuy(dlCopy.dealerId, v.model, colId, colId);
            }
            ImGui::PopStyleColor(2);
            if (!canAfford) ImGui::EndDisabled();
        }
        else
        {
            ImGui::TextDisabled("เลือกรถทางซ้ายเพื่อดูรายละเอียดและซื้อ");
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static ImU32 GetRarityColor(uint8_t rarity, int alpha = 255)
{
    if (rarity == 1) return IM_COL32(168, 85, 247, alpha);
    if (rarity == 2) return IM_COL32(250, 204, 21, alpha);
    if (rarity == 3) return IM_COL32(248, 113, 113, alpha);
    return IM_COL32(52, 211, 153, alpha);
}

static IDirect3DTexture9* LoadGachaPrizeIcon(const std::string& iconFile)
{
    if (iconFile.empty()) return nullptr;
    if (iconFile.find('\\') != std::string::npos || iconFile.find('/') != std::string::npos)
    {
        return GetOrLoadIcon("VanfestaInv\\icons\\" + iconFile);
    }
    return GetOrLoadIcon(iconFile);
}

static void SpawnGachaBurst(float cx, float cy, uint8_t rarity)
{
    g_GachaParticles.clear();
    for (int i = 0; i < 36; ++i)
    {
        float ang = (6.283185f * static_cast<float>(i)) / 36.0f + static_cast<float>((i % 3) - 1) * 0.08f;
        float spd = 120.0f + static_cast<float>((i * 53) % 190);
        GachaParticle pt{};
        pt.x = cx;
        pt.y = cy;
        pt.vx = cosf(ang) * spd;
        pt.vy = sinf(ang) * spd;
        pt.life = 0.0f;
        pt.maxLife = 0.65f + static_cast<float>((i * 17) % 45) / 100.0f;
        pt.size = 3.0f + static_cast<float>(i % 4);
        pt.rarity = rarity;
        g_GachaParticles.push_back(pt);
    }
    g_GachaFxTimer = 0.0f;
}

static void RenderGachaUI()
{
    if (!g_GachaOpen) return;

    GachaState gcCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        gcCopy = g_Gacha;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_GachaAnim += (1.0f - g_GachaAnim) * (std::min)(1.0f, dt * 13.0f);
    if (g_GachaAnim > 0.995f) g_GachaAnim = 1.0f;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    float baseW = vp->Size.x * 0.58f;
    if (baseW < 640.0f) baseW = 640.0f;
    if (baseW > 860.0f) baseW = 860.0f;
    float w = baseW * (0.94f + 0.06f * g_GachaAnim);
    float h = w * (640.0f / 1100.0f);

    ImVec2 winPos(center.x - w * 0.5f, center.y - h * 0.5f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_GachaSessionId + 60000);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_GachaAnim);
    if (ImGui::Begin("##VanfestaGacha", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_GachaAnim);

        if (g_GachaBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_GachaBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(10, 16, 24, static_cast<int>(242 * g_GachaAnim)), 16.0f);
            dl->AddRect(p0, p1, IM_COL32(168, 85, 247, static_cast<int>(200 * g_GachaAnim)), 16.0f, 0, 2.0f);
        }

        // Header
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (146.0f / 1100.0f), p0.y + h * (42.0f / 640.0f)));
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(1.22f);
        ImGui::TextColored(ImVec4(0.66f, 0.33f, 0.97f, 1.0f), "VANFESTA GACHA");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextDisabled("%s  |  เงินสด: $%d  |  ตั๋วกาชา: %d ใบ",
            gcCopy.gachaName.c_str(), gcCopy.playerCash, gcCopy.playerTickets);
        ImGui::EndGroup();

        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (1014.0f / 1100.0f), p0.y + h * (50.0f / 640.0f)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.176f, 0.216f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.20f, 0.22f, 0.92f));
        if (ImGui::Button("X", ImVec2(w * (40.0f / 1100.0f), h * (40.0f / 640.0f))))
        {
            g_GachaOpen = false;
            g_GachaSpinning = false;
            SendGachaClose();
        }
        ImGui::PopStyleColor(2);

        // Upper Spin Reel Area
        ImVec2 reel0(p0.x + w * (36.0f / 1100.0f), p0.y + h * (142.0f / 640.0f));
        ImVec2 reel1(p0.x + w * (1064.0f / 1100.0f), p0.y + h * (330.0f / 640.0f));
        float reelH = reel1.y - reel0.y;
        float midX = (reel0.x + reel1.x) * 0.5f;
        float midY = (reel0.y + reel1.y) * 0.5f;

        float cardW = w * (118.0f / 1100.0f);
        float cardH = reelH * 0.78f;
        float cardGap = w * (10.0f / 1100.0f);
        float stepX = cardW + cardGap;

        dl->PushClipRect(reel0, reel1, true);
        if (!gcCopy.prizes.empty() && !g_GachaReel.empty())
        {
            float targetOffset = 36.0f * stepX;
            float curOffset = 0.0f;
            if (g_GachaSpinning)
            {
                g_GachaSpinTime += dt;
                float t = g_GachaSpinTime / GACHA_SPIN_DUR;
                if (t >= 1.0f)
                {
                    t = 1.0f;
                    g_GachaSpinning = false;
                    uint8_t winRar = (g_GachaWinIdx >= 0 && g_GachaWinIdx < static_cast<int>(gcCopy.prizes.size()))
                        ? gcCopy.prizes[g_GachaWinIdx].rarity : 0;
                    SpawnGachaBurst(midX, midY, winRar);
                }
                float ease = 1.0f - powf(1.0f - t, 4.0f);
                curOffset = targetOffset * ease;
            }
            else if (g_GachaFxTimer >= 0.0f)
            {
                curOffset = targetOffset;
            }

            for (int r = 0; r < static_cast<int>(g_GachaReel.size()); ++r)
            {
                float cx = midX + static_cast<float>(r) * stepX - curOffset;
                if (cx + cardW < reel0.x - 20.0f || cx - cardW > reel1.x + 20.0f) continue;

                int pIdx = g_GachaReel[r];
                if (pIdx < 0 || pIdx >= static_cast<int>(gcCopy.prizes.size())) continue;
                const auto& pr = gcCopy.prizes[pIdx];

                float popScale = 1.0f;
                if (!g_GachaSpinning && g_GachaFxTimer >= 0.0f && r == 36)
                {
                    float bt = (std::min)(1.0f, g_GachaFxTimer / 0.25f);
                    popScale = 1.0f + 0.14f * sinf(bt * 3.14159f);
                }

                float cw = cardW * popScale;
                float ch = cardH * popScale;
                ImVec2 c0(cx - cw * 0.5f, midY - ch * 0.5f);
                ImVec2 c1(cx + cw * 0.5f, midY + ch * 0.5f);

                ImU32 rCol = GetRarityColor(pr.rarity, a255);
                dl->AddRectFilled(c0, c1, IM_COL32(15, 24, 34, 230), 10.0f);
                dl->AddRect(c0, c1, rCol, 10.0f, 0, (r == 36 && !g_GachaSpinning && g_GachaFxTimer >= 0.0f) ? 3.0f : 1.8f);

                IDirect3DTexture9* tex = LoadGachaPrizeIcon(pr.iconFile);
                if (tex)
                {
                    float ipad = cw * 0.20f;
                    dl->AddImage((ImTextureID)(intptr_t)tex,
                        ImVec2(c0.x + ipad, c0.y + ch * 0.12f),
                        ImVec2(c1.x - ipad, c0.y + ch * 0.70f));
                }
                else
                {
                    dl->AddCircleFilled(ImVec2(cx, midY - ch * 0.10f), cw * 0.22f, rCol);
                }

                ImVec2 lSz = ImGui::CalcTextSize(pr.label.c_str());
                float lx = (std::max)(c0.x + 4.0f, cx - lSz.x * 0.5f);
                dl->AddText(ImVec2(lx, c1.y - ImGui::GetFontSize() - 6.0f), IM_COL32(241, 245, 249, a255), pr.label.c_str());
            }
        }
        else if (!gcCopy.prizes.empty())
        {
            ImVec2 tSz = ImGui::CalcTextSize("กดปุ่มด้านล่างเพื่อเริ่มสุ่มกาชา!");
            dl->AddText(ImVec2(midX - tSz.x * 0.5f, midY - tSz.y * 0.5f), IM_COL32(148, 163, 184, a255), "กดปุ่มด้านล่างเพื่อเริ่มสุ่มกาชา!");
        }

        // Center Laser Needle
        dl->AddLine(ImVec2(midX, reel0.y + 4.0f), ImVec2(midX, reel1.y - 4.0f), IM_COL32(250, 204, 21, 220), 2.5f);
        dl->AddTriangleFilled(ImVec2(midX - 8.0f, reel0.y + 2.0f), ImVec2(midX + 8.0f, reel0.y + 2.0f), ImVec2(midX, reel0.y + 14.0f), IM_COL32(250, 204, 21, 255));
        dl->AddTriangleFilled(ImVec2(midX - 8.0f, reel1.y - 2.0f), ImVec2(midX + 8.0f, reel1.y - 2.0f), ImVec2(midX, reel1.y - 14.0f), IM_COL32(250, 204, 21, 255));

        // Option 2: Shockwave Ring & Particle Burst
        if (g_GachaFxTimer >= 0.0f && !g_GachaSpinning)
        {
            g_GachaFxTimer += dt;
            if (g_GachaFxTimer < 0.85f)
            {
                float rt = g_GachaFxTimer / 0.85f;
                float radius = 24.0f + rt * 150.0f;
                int ra = static_cast<int>(220.0f * (1.0f - rt));
                uint8_t winRar = (g_GachaWinIdx >= 0 && g_GachaWinIdx < static_cast<int>(gcCopy.prizes.size()))
                    ? gcCopy.prizes[g_GachaWinIdx].rarity : 0;
                dl->AddCircle(ImVec2(midX, midY), radius, GetRarityColor(winRar, ra), 48, 3.5f * (1.0f - rt * 0.6f));
            }
            for (auto it = g_GachaParticles.begin(); it != g_GachaParticles.end(); )
            {
                it->life += dt;
                if (it->life >= it->maxLife)
                {
                    it = g_GachaParticles.erase(it);
                    continue;
                }
                it->x += it->vx * dt;
                it->y += it->vy * dt;
                it->vy += 180.0f * dt;
                int pa = static_cast<int>(255.0f * (1.0f - it->life / it->maxLife));
                dl->AddCircleFilled(ImVec2(it->x, it->y), it->size, GetRarityColor(it->rarity, pa));
                ++it;
            }
        }
        dl->PopClipRect();

        // Lower Prize Pool Showcase
        ImVec2 poolPos(p0.x + w * (44.0f / 1100.0f), p0.y + h * (360.0f / 640.0f));
        ImVec2 poolSz(w * (1012.0f / 1100.0f), h * (164.0f / 640.0f));
        ImGui::SetCursorScreenPos(poolPos);
        ImGui::BeginChild("##GachaPool", poolSz, false, ImGuiWindowFlags_NoBackground);
        float pCardW = (poolSz.x - 16.0f - 7.0f * 8.0f) / 6.0f;
        float pCardH = poolSz.y - 14.0f;
        for (int i = 0; i < static_cast<int>(gcCopy.prizes.size()); ++i)
        {
            if (i > 0 && (i % 6) != 0) ImGui::SameLine(0.0f, 8.0f);
            const auto& pr = gcCopy.prizes[i];
            ImVec2 c0 = ImGui::GetCursorScreenPos();
            ImVec2 c1(c0.x + pCardW, c0.y + pCardH);
            ImGui::Dummy(ImVec2(pCardW, pCardH));
            ImDrawList* pdl = ImGui::GetWindowDrawList();
            pdl->AddRectFilled(c0, c1, IM_COL32(15, 24, 34, 210), 8.0f);
            pdl->AddRect(c0, c1, GetRarityColor(pr.rarity, 210), 8.0f, 0, 1.5f);

            IDirect3DTexture9* tex = LoadGachaPrizeIcon(pr.iconFile);
            if (tex)
            {
                float pad = pCardW * 0.24f;
                pdl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(c0.x + pad, c0.y + 10.0f), ImVec2(c1.x - pad, c0.y + pCardH * 0.62f));
            }
            char pctBuf[24];
            snprintf(pctBuf, sizeof(pctBuf), "%.1f%%", static_cast<float>(pr.pct10) / 10.0f);
            pdl->AddText(ImVec2(c0.x + 6.0f, c0.y + 4.0f), GetRarityColor(pr.rarity, 255), pctBuf);
            pdl->AddText(ImVec2(c0.x + 6.0f, c1.y - ImGui::GetFontSize() - 4.0f), IM_COL32(235, 245, 250, 255), pr.label.c_str());
        }
        ImGui::EndChild();

        // Bottom Action Bar
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (36.0f / 1100.0f), p0.y + h * (548.0f / 640.0f)));
        if (g_GachaSpinning)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.90f, 0.60f, 0.10f, 0.95f));
            if (ImGui::Button("ข้ามอนิเมชัน (Skip)", ImVec2(w * (240.0f / 1100.0f), 42.0f)))
            {
                g_GachaSpinTime = GACHA_SPIN_DUR;
            }
            ImGui::PopStyleColor();
        }
        else
        {
            bool busy = g_GachaWaiting;
            if (busy) ImGui::BeginDisabled();
            if (gcCopy.costCash > 0)
            {
                char btnCash[64];
                snprintf(btnCash, sizeof(btnCash), "สุ่มด้วยเงินสด ($%d)", gcCopy.costCash);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 0.96f));
                if (ImGui::Button(btnCash, ImVec2(w * (260.0f / 1100.0f), 42.0f)))
                {
                    g_GachaWaiting = true;
                    g_GachaResultMsg.clear();
                    g_GachaFxTimer = -1.0f;
                    SendGachaSpin(gcCopy.gachaId, 0);
                }
                ImGui::PopStyleColor();
                ImGui::SameLine();
            }
            if (gcCopy.ticketItemId > 0)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.25f, 0.85f, 0.96f));
                if (ImGui::Button("สุ่มด้วยตั๋วกาชา (1 ใบ)", ImVec2(w * (240.0f / 1100.0f), 42.0f)))
                {
                    g_GachaWaiting = true;
                    g_GachaResultMsg.clear();
                    g_GachaFxTimer = -1.0f;
                    SendGachaSpin(gcCopy.gachaId, 1);
                }
                ImGui::PopStyleColor();
                ImGui::SameLine();
            }
            if (busy) ImGui::EndDisabled();

            if (!g_GachaResultMsg.empty() && g_GachaFxTimer >= 0.0f)
            {
                ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.08f, 1.0f), "  %s", g_GachaResultMsg.c_str());
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static void RenderFactionUI()
{
    if (!g_FactionOpen) return;

    FactionState fcCopy{};
    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        fcCopy = g_Faction;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    g_FactionAnim += (1.0f - g_FactionAnim) * (std::min)(1.0f, dt * 13.0f);
    if (g_FactionAnim > 0.995f) g_FactionAnim = 1.0f;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 center = vp->GetCenter();

    float baseW = vp->Size.x * 0.58f;
    if (baseW < 640.0f) baseW = 640.0f;
    if (baseW > 860.0f) baseW = 860.0f;
    float w = baseW * (0.94f + 0.06f * g_FactionAnim);
    float h = w * (640.0f / 1100.0f);

    ImVec2 winPos(center.x - w * 0.5f, center.y - h * 0.5f);
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;

    ImGui::PushID(g_FactionSessionId + 70000);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_FactionAnim);
    if (ImGui::Begin("##VanfestaFaction", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p0 = winPos;
        ImVec2 p1(p0.x + w, p0.y + h);
        int a255 = static_cast<int>(255.0f * g_FactionAnim);

        if (g_FactionBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_FactionBgTexture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(10, 17, 26, static_cast<int>(242 * g_FactionAnim)), 16.0f);
            dl->AddRect(p0, p1, IM_COL32(56, 189, 248, static_cast<int>(200 * g_FactionAnim)), 16.0f, 0, 2.0f);
        }

        // Header
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (146.0f / 1100.0f), p0.y + h * (42.0f / 640.0f)));
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(1.22f);
        ImGui::TextColored(ImVec4(0.22f, 0.74f, 0.97f, 1.0f), "%s", fcCopy.name.c_str());
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextDisabled("ยศของคุณ: %d  |  สมาชิกออนไลน์: %d / %d คน  |  กด H เพื่อเปิด/ปิด",
            fcCopy.myRank, static_cast<int>(fcCopy.members.size()), fcCopy.maxMembers);
        ImGui::EndGroup();

        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * (1014.0f / 1100.0f), p0.y + h * (50.0f / 640.0f)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.176f, 0.216f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.20f, 0.22f, 0.92f));
        if (ImGui::Button("X", ImVec2(w * (40.0f / 1100.0f), h * (40.0f / 640.0f))))
        {
            g_FactionOpen = false;
            SendFactionClose();
        }
        ImGui::PopStyleColor(2);

        // Left Panel: Nearby / Members (32..462, 140..604)
        ImVec2 leftPos(p0.x + w * (46.0f / 1100.0f), p0.y + h * (154.0f / 640.0f));
        ImVec2 leftSz(w * (402.0f / 1100.0f), h * (436.0f / 640.0f));
        ImGui::SetCursorScreenPos(leftPos);
        ImGui::BeginChild("##FactLeft", leftSz, false, ImGuiWindowFlags_NoBackground);
        float tabW = (leftSz.x - 10.0f) * 0.5f;
        ImGui::PushStyleColor(ImGuiCol_Button, g_FactionLeftTab == 0 ? ImVec4(0.08f, 0.55f, 0.78f, 1.0f) : ImVec4(0.12f, 0.18f, 0.24f, 1.0f));
        if (ImGui::Button("คนใกล้ตัว", ImVec2(tabW, 32.0f))) g_FactionLeftTab = 0;
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, g_FactionLeftTab == 1 ? ImVec4(0.08f, 0.55f, 0.78f, 1.0f) : ImVec4(0.12f, 0.18f, 0.24f, 1.0f));
        if (ImGui::Button("สมาชิกออนไลน์", ImVec2(tabW, 32.0f))) g_FactionLeftTab = 1;
        ImGui::PopStyleColor();
        ImGui::Spacing();

        if (g_FactionLeftTab == 0)
        {
            if (fcCopy.nearby.empty()) ImGui::TextDisabled("ไม่มีผู้เล่นอยู่ใกล้ตัว");
            for (const auto& n : fcCopy.nearby)
            {
                bool sel = (g_FactionSelTarget == n.id);
                char row[96];
                snprintf(row, sizeof(row), "[%d] %s (%.1fm)%s", n.id, n.name.c_str(), n.dist, n.cuffed ? " [ล็อก]" : "");
                ImGui::PushID(n.id + 100);
                if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.06f, 0.50f, 0.40f, 1.0f));
                if (ImGui::Button(row, ImVec2(leftSz.x - 6.0f, 34.0f))) g_FactionSelTarget = n.id;
                if (sel) ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        else
        {
            for (const auto& m : fcCopy.members)
            {
                bool sel = (g_FactionSelTarget == m.id);
                char row[96];
                snprintf(row, sizeof(row), "[%d] %s (ยศ %d)", m.id, m.name.c_str(), m.rank);
                ImGui::PushID(m.id + 500);
                if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.06f, 0.50f, 0.40f, 1.0f));
                if (ImGui::Button(row, ImVec2(leftSz.x - 6.0f, 34.0f))) g_FactionSelTarget = m.id;
                if (sel) ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        // Right Panel: Department Actions (480..1068, 140..604)
        ImVec2 rightPos(p0.x + w * (496.0f / 1100.0f), p0.y + h * (154.0f / 640.0f));
        ImVec2 rightSz(w * (556.0f / 1100.0f), h * (436.0f / 640.0f));
        ImGui::SetCursorScreenPos(rightPos);
        ImGui::BeginChild("##FactRight", rightSz, false, ImGuiWindowFlags_NoBackground);
        ImGui::TextColored(ImVec4(0.204f, 0.827f, 0.600f, 1.0f),
            g_FactionSelTarget >= 0 ? "เป้าหมายที่เลือก: ID %d" : "กรุณาเลือกเป้าหมายทางซ้าย", g_FactionSelTarget);
        ImGui::Separator();

        float halfW = (rightSz.x - 16.0f) * 0.5f;
        float thirdW = (rightSz.x - 24.0f) / 3.0f;

        if (fcCopy.type == 1) // Police
        {
            ImGui::PushStyleColor(ImGuiCol_Button, g_FactPoliceTab == 0 ? ImVec4(0.10f, 0.50f, 0.80f, 1.0f) : ImVec4(0.12f, 0.18f, 0.24f, 1.0f));
            if (ImGui::Button("ควบคุมตัว / ค้นตัว", ImVec2(halfW, 30.0f))) g_FactPoliceTab = 0;
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, g_FactPoliceTab == 1 ? ImVec4(0.78f, 0.22f, 0.25f, 1.0f) : ImVec4(0.12f, 0.18f, 0.24f, 1.0f));
            if (ImGui::Button("คดีออโต้ / ส่งเรือนจำ", ImVec2(halfW, 30.0f))) g_FactPoliceTab = 1;
            ImGui::PopStyleColor();
            ImGui::Spacing();

            if (g_FactPoliceTab == 0)
            {
                if (ImGui::Button("ใส่กุญแจมือ", ImVec2(halfW, 34.0f))) SendFactionAction(1, g_FactionSelTarget);
                ImGui::SameLine();
                if (ImGui::Button("ถอดกุญแจมือ", ImVec2(halfW, 34.0f))) SendFactionAction(2, g_FactionSelTarget);

                if (ImGui::Button("ลากตัว / ปล่อย", ImVec2(thirdW, 34.0f))) SendFactionAction(3, g_FactionSelTarget);
                ImGui::SameLine();
                if (ImGui::Button("ยัดขึ้นรถ", ImVec2(thirdW, 34.0f))) SendFactionAction(4, g_FactionSelTarget);
                ImGui::SameLine();
                if (ImGui::Button("เอาลงรถ", ImVec2(thirdW, 34.0f))) SendFactionAction(5, g_FactionSelTarget);

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.45f, 0.72f, 1.0f));
                if (ImGui::Button("ค้นตัวดูของในกระเป๋า", ImVec2(rightSz.x - 8.0f, 34.0f))) SendFactionAction(6, g_FactionSelTarget);
                ImGui::PopStyleColor();

                if (fcCopy.searchTargetId >= 0)
                {
                    ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.08f, 1.0f), "กระเป๋าของ %s:", fcCopy.searchTargetName.c_str());
                    ImGui::BeginChild("##SearchBox", ImVec2(rightSz.x - 8.0f, 130.0f), true);
                    if (fcCopy.searchItems.empty()) ImGui::TextDisabled("กระเป๋าว่างเปล่า");
                    for (const auto& si : fcCopy.searchItems)
                    {
                        ImGui::PushID(si.slot + 900);
                        ImGui::Text("%s (x%d)", si.name.c_str(), si.amt);
                        ImGui::SameLine(rightSz.x - 106.0f);
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.78f, 0.22f, 0.25f, 1.0f));
                        if (ImGui::Button("ยึดของ", ImVec2(76.0f, 22.0f)))
                        {
                            SendFactionAction(7, fcCopy.searchTargetId, si.slot);
                        }
                        ImGui::PopStyleColor();
                        ImGui::PopID();
                    }
                    ImGui::EndChild();
                }
            }
            else
            {
                auto drawCrimeRow = [&](const char* id, const char* label, int& count, const char* note) {
                    ImGui::PushID(id);
                    ImGui::Text("%s", label);
                    ImGui::SameLine(rightSz.x - 195.0f);
                    ImGui::TextDisabled("%s", note);
                    ImGui::SameLine(rightSz.x - 102.0f);
                    if (ImGui::Button("-", ImVec2(26.0f, 24.0f)) && count > 0) count--;
                    ImGui::SameLine();
                    ImGui::Text("%2d", count);
                    ImGui::SameLine();
                    if (ImGui::Button("+", ImVec2(26.0f, 24.0f)) && count < 99) count++;
                    ImGui::PopID();
                };

                drawCrimeRow("cc1", "ปูน (5น. / $1,000)",   g_CrimeCement,   "ต่อชิ้น");
                drawCrimeRow("cc2", "สายไฟ (5น. / $1,000)", g_CrimeWire,     "ต่อชิ้น");
                drawCrimeRow("cc3", "กัญชา (5น. / $1,000)", g_CrimeWeed,     "ต่อชิ้น");
                drawCrimeRow("cc4", "เวลาเพิ่มเอง (นาที)",  g_CrimeExtraMin, "เพิ่มเติม");

                int totalItems = g_CrimeCement + g_CrimeWire + g_CrimeWeed;
                int rawMins    = totalItems * 5 + g_CrimeExtraMin;
                if (g_CrimeBailMin > rawMins) g_CrimeBailMin = rawMins;
                if (g_CrimeBailMin < 0) g_CrimeBailMin = 0;

                ImGui::PushID("cc5");
                ImGui::Text("ประกัน (-1น. / +$1,000)");
                ImGui::SameLine(rightSz.x - 195.0f);
                ImGui::TextDisabled("ลดเวลา");
                ImGui::SameLine(rightSz.x - 102.0f);
                if (ImGui::Button("-", ImVec2(26.0f, 24.0f)) && g_CrimeBailMin > 0) g_CrimeBailMin--;
                ImGui::SameLine();
                ImGui::Text("%2d", g_CrimeBailMin);
                ImGui::SameLine();
                if (ImGui::Button("+", ImVec2(26.0f, 24.0f)) && g_CrimeBailMin < rawMins) g_CrimeBailMin++;
                ImGui::PopID();

                int finalMins  = rawMins - g_CrimeBailMin;
                int totalFine  = totalItems * 1000 + g_CrimeBailMin * 1000;

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.08f, 1.0f),
                    "จำคุก: %d นาที  |  จ่ายรวม: $%d (ประกัน %d น.)", finalMins, totalFine, g_CrimeBailMin);

                ImGui::SetNextItemWidth(rightSz.x - 8.0f);
                ImGui::InputTextWithHint("##jrsn", "ข้อหาเพิ่มเติม (ถ้ามี)...", g_FactJailReason, sizeof(g_FactJailReason));

                if (rawMins < 1) ImGui::BeginDisabled();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.20f, 0.22f, 1.0f));
                if (ImGui::Button("ส่งเรือนจำ + ปรับ + ประกาศ", ImVec2(rightSz.x - 8.0f, 36.0f)))
                {
                    std::string rsn;
                    if (g_CrimeCement > 0) rsn += "ปูน x" + std::to_string(g_CrimeCement);
                    if (g_CrimeWire > 0)   { if (!rsn.empty()) rsn += ", "; rsn += "สายไฟ x" + std::to_string(g_CrimeWire); }
                    if (g_CrimeWeed > 0)   { if (!rsn.empty()) rsn += ", "; rsn += "กัญชา x" + std::to_string(g_CrimeWeed); }
                    if (g_CrimeBailMin > 0){ if (!rsn.empty()) rsn += " | "; rsn += "ประกัน " + std::to_string(g_CrimeBailMin) + "น."; }
                    if (g_FactJailReason[0] != '\0')
                    {
                        if (!rsn.empty()) rsn += " | ";
                        rsn += g_FactJailReason;
                    }
                    if (rsn.empty()) rsn = "ทำผิดกฎหมาย";
                    SendFactionAction(8, g_FactionSelTarget, finalMins, rsn.c_str(), totalFine);
                    g_CrimeCement = g_CrimeWire = g_CrimeWeed = g_CrimeExtraMin = g_CrimeBailMin = 0;
                    g_FactJailReason[0] = '\0';
                }
                ImGui::PopStyleColor();
                if (rawMins < 1) ImGui::EndDisabled();
            }
        }
        else if (fcCopy.type == 2) // Medic
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.22f, 0.35f, 1.0f));
            if (ImGui::Button("รักษาผู้ป่วย (+100 HP)", ImVec2(rightSz.x - 8.0f, 44.0f)))
                SendFactionAction(9, g_FactionSelTarget);
            ImGui::PopStyleColor();
        }
        else if (fcCopy.type == 3) // Mechanic
        {
            if (ImGui::Button("ซ่อมรถให้เป้าหมาย", ImVec2(halfW, 44.0f))) SendFactionAction(10, g_FactionSelTarget);
            ImGui::SameLine();
            if (ImGui::Button("เติมน้ำมันฉุกเฉิน +35%", ImVec2(halfW, 44.0f))) SendFactionAction(11, g_FactionSelTarget);
        }
        else if (fcCopy.type == 4) // Council
        {
            ImGui::SetNextItemWidth(rightSz.x - 8.0f);
            ImGui::InputTextWithHint("##govtxt", "ข้อความประกาศสภา...", g_FactGovBuf, sizeof(g_FactGovBuf));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.65f, 0.10f, 1.0f));
            if (ImGui::Button("ประกาศสภา (ขึ้นกลางจอบน)", ImVec2(rightSz.x - 8.0f, 40.0f)))
            {
                SendFactionAction(12, -1, 0, g_FactGovBuf);
                g_FactGovBuf[0] = '\0';
            }
            ImGui::PopStyleColor();
        }

        if (fcCopy.myRank >= 4)
        {
            ImGui::Spacing();
            ImGui::Separator();
            if (ImGui::Button("เชิญเข้าสังกัด", ImVec2(halfW, 32.0f))) SendFactionAction(14, g_FactionSelTarget);
            ImGui::SameLine();
            if (ImGui::Button("ไล่ออกจากสังกัด", ImVec2(halfW, 32.0f))) SendFactionAction(15, g_FactionSelTarget);
        }

        if (fcCopy.type == 5 && fcCopy.myRank >= 5) // Gang Leader Color Picker
        {
            static const int32_t kGangCols[6] = {
                (int32_t)0x34D399FF, (int32_t)0x38BDF8FF, (int32_t)0xF43F5EFF,
                (int32_t)0xA855F7FF, (int32_t)0xFACC15FF, (int32_t)0xFB923CFF
            };
            static const ImVec4 kGangUi[6] = {
                ImVec4(0.20f,0.83f,0.60f,1.0f), ImVec4(0.22f,0.74f,0.97f,1.0f), ImVec4(0.96f,0.25f,0.37f,1.0f),
                ImVec4(0.66f,0.33f,0.97f,1.0f), ImVec4(0.98f,0.80f,0.08f,1.0f), ImVec4(0.98f,0.57f,0.24f,1.0f)
            };
            ImGui::Text("เปลี่ยนสีประจำแก๊ง:");
            for (int ci = 0; ci < 6; ++ci)
            {
                if (ci > 0) ImGui::SameLine();
                ImGui::PushID(ci + 1200);
                ImGui::PushStyleColor(ImGuiCol_Button, kGangUi[ci]);
                if (ImGui::Button("##gc", ImVec2(34.0f, 26.0f))) SendFactionAction(13, -1, kGangCols[ci]);
                ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

static void RenderNotifyUI()
{
    std::vector<NotifyToast> snapshot;
    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;

    {
        std::lock_guard<std::mutex> lk(g_InvMutex);
        for (auto it = g_NotifyToasts.begin(); it != g_NotifyToasts.end(); )
        {
            it->age += dt;
            if (it->age >= it->duration)
                it = g_NotifyToasts.erase(it);
            else
                ++it;
        }
        snapshot = g_NotifyToasts;
    }

    if (snapshot.empty()) return;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    if (!dl || !vp) return;

    const float baseX = 18.0f;
    float curY = vp->Size.y * 0.30f;
    const float minW = 280.0f;
    const float maxW = 390.0f;
    const float padX = 14.0f;
    const float padY = 10.0f;

    int startIdx = static_cast<int>(snapshot.size()) > 5 ? static_cast<int>(snapshot.size()) - 5 : 0;
    for (int i = startIdx; i < static_cast<int>(snapshot.size()); ++i)
    {
        const auto& t = snapshot[i];

        float tIn = t.age / 0.28f;
        if (tIn > 1.0f) tIn = 1.0f;
        float easeOut = 1.0f - (1.0f - tIn) * (1.0f - tIn) * (1.0f - tIn);

        float rem = t.duration - t.age;
        float alpha = (rem < 0.55f) ? (rem / 0.55f) : tIn;
        if (alpha < 0.0f) alpha = 0.0f;
        if (alpha > 1.0f) alpha = 1.0f;

        if (t.type == 4) // Top-Center Announcement Banner (Jail / Council)
        {
            float slideY = -60.0f * (1.0f - easeOut);
            float maxBW = vp->Size.x * 0.52f;
            if (maxBW < 420.0f) maxBW = 420.0f;
            ImVec2 tagSz = ImGui::CalcTextSize(t.tag.c_str());
            ImVec2 msgSz = ImGui::CalcTextSize(t.msg.c_str(), nullptr, false, maxBW - 36.0f);
            float bw = (std::max)(380.0f, (std::min)(maxBW, (std::max)(tagSz.x, msgSz.x) + 44.0f));
            float bh = 22.0f + tagSz.y + msgSz.y + 10.0f;
            ImVec2 b0(vp->GetCenter().x - bw * 0.5f, 22.0f + slideY);
            ImVec2 b1(b0.x + bw, b0.y + bh);

            ImU32 bAccent = (t.tag.find("JAIL") != std::string::npos)
                ? IM_COL32(248, 113, 113, static_cast<int>(255 * alpha))
                : IM_COL32(250, 204, 21, static_cast<int>(255 * alpha));

            dl->AddRectFilled(ImVec2(b0.x + 2, b0.y + 3), ImVec2(b1.x + 2, b1.y + 3), IM_COL32(0, 0, 0, static_cast<int>(150 * alpha)), 12.0f);
            dl->AddRectFilled(b0, b1, IM_COL32(12, 18, 26, static_cast<int>(240 * alpha)), 12.0f);
            dl->AddRect(b0, b1, bAccent, 12.0f, 0, 2.0f);

            dl->AddText(ImVec2(vp->GetCenter().x - tagSz.x * 0.5f, b0.y + 8.0f), bAccent, t.tag.c_str());
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                ImVec2(vp->GetCenter().x - msgSz.x * 0.5f, b0.y + 12.0f + tagSz.y),
                IM_COL32(248, 250, 252, static_cast<int>(255 * alpha)),
                t.msg.c_str(), nullptr, maxBW - 36.0f);
            continue;
        }

        float slideX = -320.0f * (1.0f - easeOut);
        if (rem < 0.55f) slideX -= 28.0f * (1.0f - alpha);

        ImU32 accentCol = IM_COL32(56, 189, 248, static_cast<int>(255 * alpha)); // INFO cyan
        if (t.type == 1)      accentCol = IM_COL32(52, 211, 153, static_cast<int>(255 * alpha)); // OK emerald
        else if (t.type == 2) accentCol = IM_COL32(248, 113, 113, static_cast<int>(255 * alpha)); // ERR coral
        else if (t.type == 3) accentCol = IM_COL32(250, 204, 21, static_cast<int>(255 * alpha));  // WARN gold

        float wrapW = maxW - padX * 2.0f - 8.0f;
        ImVec2 tagSz = ImGui::CalcTextSize(t.tag.c_str());
        ImVec2 msgSz = ImGui::CalcTextSize(t.msg.c_str(), nullptr, false, wrapW);
        float cardW = (std::max)(minW, (std::min)(maxW, (std::max)(tagSz.x, msgSz.x) + padX * 2.0f + 10.0f));
        float cardH = padY * 2.0f + tagSz.y + 4.0f + msgSz.y + 6.0f;

        ImVec2 p0(baseX + slideX, curY);
        ImVec2 p1(p0.x + cardW, p0.y + cardH);

        // Soft shadow + dark obsidian glass card
        dl->AddRectFilled(ImVec2(p0.x + 2.0f, p0.y + 3.0f), ImVec2(p1.x + 2.0f, p1.y + 3.0f), IM_COL32(0, 0, 0, static_cast<int>(130 * alpha)), 10.0f);
        dl->AddRectFilled(p0, p1, IM_COL32(10, 18, 24, static_cast<int>(232 * alpha)), 10.0f);
        dl->AddRect(p0, p1, IM_COL32(52, 211, 153, static_cast<int>(75 * alpha)), 10.0f, 0, 1.2f);

        // Left colored accent bar
        dl->AddRectFilled(ImVec2(p0.x, p0.y + 4.0f), ImVec2(p0.x + 4.5f, p1.y - 4.0f), accentCol, 3.0f);

        // Tag & Body text
        dl->AddText(ImVec2(p0.x + padX + 4.0f, p0.y + padY), accentCol, t.tag.c_str());
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
            ImVec2(p0.x + padX + 4.0f, p0.y + padY + tagSz.y + 4.0f),
            IM_COL32(241, 245, 249, static_cast<int>(255 * alpha)),
            t.msg.c_str(), nullptr, wrapW);

        // Thin countdown bar at bottom
        float frac = 1.0f - (t.age / t.duration);
        if (frac < 0.0f) frac = 0.0f;
        dl->AddRectFilled(ImVec2(p0.x + 6.0f, p1.y - 3.0f), ImVec2(p0.x + 6.0f + (cardW - 12.0f) * frac, p1.y - 1.0f), accentCol, 1.0f);

        curY += cardH + 8.0f;
    }
}

static void RenderJobProgressUI()
{
    uint32_t nowMs = GetTickCount();
    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    float t = static_cast<float>(nowMs) * 0.001f;

    bool showFlash = (!g_JobWorking && nowMs < g_JobCompleteFlashEnd);
    if (!g_JobWorking && !showFlash && g_JobParticles.empty()) return;

    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    float cardW = 400.0f;
    float cardH = 76.0f;
    float cx = io.DisplaySize.x * 0.5f;
    float cy = io.DisplaySize.y * 0.80f;
    ImVec2 p0(cx - cardW * 0.5f, cy - cardH * 0.5f);
    ImVec2 p1(cx + cardW * 0.5f, cy + cardH * 0.5f);

    float progress = 1.0f;
    float remSec = 0.0f;
    if (g_JobWorking && g_JobDurMs > 0)
    {
        uint32_t elapsed = nowMs - g_JobStartMs;
        progress = static_cast<float>(elapsed) / static_cast<float>(g_JobDurMs);
        if (progress > 1.0f) progress = 1.0f;
        if (progress < 0.0f) progress = 0.0f;
        remSec = (g_JobDurMs > elapsed) ? static_cast<float>(g_JobDurMs - elapsed) * 0.001f : 0.0f;
    }

    float pulse = 0.65f + 0.35f * sinf(t * 6.0f);
    ImU32 colMain = (g_JobMode == 1) ? IM_COL32(251, 191, 36, 255) : IM_COL32(46, 229, 157, 255);
    ImU32 colGlow = (g_JobMode == 1) ? IM_COL32(251, 191, 36, static_cast<int>(65 * pulse)) : IM_COL32(46, 229, 157, static_cast<int>(65 * pulse));
    ImU32 colAlt  = IM_COL32(56, 189, 248, 255);

    if (showFlash)
    {
        colMain = IM_COL32(52, 211, 153, 255);
        colGlow = IM_COL32(52, 211, 153, 110);
        colAlt  = IM_COL32(250, 204, 21, 255);
    }

    if (g_JobWorking || showFlash)
    {
        // Soft outer neon aura
        for (int g = 2; g >= 1; --g)
        {
            float pad = g * 4.0f;
            dl->AddRectFilled(ImVec2(p0.x - pad, p0.y - pad), ImVec2(p1.x + pad, p1.y + pad),
                (colGlow & 0x00FFFFFF) | (static_cast<ImU32>(18 * (3 - g) * pulse) << 24), 12.0f);
        }

        if (g_JobBgTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_JobBgTexture, p0, p1);
        }
        else
        {
            dl->AddRectFilled(p0, p1, IM_COL32(10, 16, 28, 236), 10.0f);
            dl->AddRect(p0, p1, (colMain & 0x00FFFFFF) | (200u << 24), 10.0f, 0, 1.5f);
            dl->AddRectFilled(ImVec2(p0.x + 78.0f, p0.y + 38.0f), ImVec2(p1.x - 18.0f, p0.y + 57.0f), IM_COL32(15, 23, 42, 225), 4.0f);
        }

        // Left Logo Reveal (bottom -> top fill from 0% to 100%)
        ImVec2 logoP0(p0.x + 11.0f, p0.y + 21.0f);
        ImVec2 logoP1(p0.x + 69.0f, p0.y + 55.0f);
        if (g_JobLogoTexture)
        {
            dl->AddImage((ImTextureID)(intptr_t)g_JobLogoTexture, logoP0, logoP1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(180, 200, 220, 55));
            if (progress > 0.01f)
            {
                float uvTop = 1.0f - progress;
                float drawTop = logoP0.y + (logoP1.y - logoP0.y) * uvTop;
                dl->AddImage((ImTextureID)(intptr_t)g_JobLogoTexture,
                    ImVec2(logoP0.x, drawTop), logoP1,
                    ImVec2(0.0f, uvTop), ImVec2(1.0f, 1.0f),
                    IM_COL32(255, 255, 255, 255));
            }
        }
        else
        {
            ImVec2 ringC(p0.x + 40.0f, p0.y + cardH * 0.5f);
            dl->AddCircle(ringC, 20.0f, IM_COL32(30, 41, 59, 220), 24, 3.5f);
            dl->PathClear();
            dl->PathArcTo(ringC, 20.0f, -1.570796f, -1.570796f + progress * 6.283185f, 24);
            dl->PathStroke(colMain, 0, 4.0f);
        }

        // Header & Percentage
        float bx0 = p0.x + 82.0f;
        float bx1 = p1.x - 18.0f;
        if (showFlash)
        {
            dl->AddText(ImVec2(bx0, p0.y + 13.0f), colMain, g_JobCompleteMsg.c_str());
        }
        else
        {
            char headBuf[96];
            snprintf(headBuf, sizeof(headBuf), "%s  (%d%%)", g_JobTitle.c_str(), static_cast<int>(progress * 100.0f));
            dl->AddText(ImVec2(bx0, p0.y + 13.0f), IM_COL32(241, 245, 249, 255), headBuf);
            char timeBuf[48];
            snprintf(timeBuf, sizeof(timeBuf), "%.1fs [X] ยกเลิก", remSec);
            ImVec2 tSz = ImGui::CalcTextSize(timeBuf);
            dl->AddText(ImVec2(bx1 - tSz.x, p0.y + 14.0f), IM_COL32(148, 163, 184, 255), timeBuf);
        }

        // Skewed Energy Progress Bar (matching job_bg.png track: 84..382, 39..56)
        float barTop = p0.y + 39.0f;
        float barBot = p0.y + 56.0f;
        float xStartTop = p0.x + 85.0f;
        float xStartBot = p0.x + 77.0f;
        float barLen = 297.0f * progress;

        if (barLen > 3.0f)
        {
            ImVec2 q0(xStartTop, barTop);
            ImVec2 q1(xStartTop + barLen, barTop);
            ImVec2 q2(xStartBot + barLen, barBot);
            ImVec2 q3(xStartBot, barBot);
            dl->AddQuadFilled(q0, q1, q2, q3, colMain);

            // Animated shimmer wave inside skewed bar
            dl->PushClipRect(ImVec2(xStartBot, barTop), ImVec2(xStartTop + barLen, barBot), true);
            float waveX = xStartTop + fmodf(t * 210.0f, 360.0f) - 60.0f;
            dl->AddQuadFilled(
                ImVec2(waveX, barTop), ImVec2(waveX + 24.0f, barTop),
                ImVec2(waveX + 8.0f, barBot), ImVec2(waveX - 16.0f, barBot),
                IM_COL32(255, 255, 255, 85)
            );
            dl->PopClipRect();

            // Glowing tip + rising sparks
            float tipX = (q1.x + q2.x) * 0.5f;
            float tipY = (barTop + barBot) * 0.5f;
            dl->AddCircleFilled(ImVec2(tipX, tipY), 8.0f, (colAlt & 0x00FFFFFF) | (95u << 24));
            dl->AddCircleFilled(ImVec2(tipX, tipY), 3.5f, IM_COL32(255, 255, 255, 240));

            if (g_JobWorking && (rand() % 3 == 0))
            {
                JobParticle jp{};
                jp.x = tipX + ((rand() % 7) - 3);
                jp.y = tipY + ((rand() % 9) - 4);
                jp.vx = -25.0f + static_cast<float>(rand() % 50);
                jp.vy = -35.0f - static_cast<float>(rand() % 45);
                jp.life = 0.0f;
                jp.maxLife = 0.45f + static_cast<float>(rand() % 35) * 0.01f;
                jp.size = 2.0f + static_cast<float>(rand() % 22) * 0.1f;
                jp.col = (rand() % 2) ? colMain : colAlt;
                g_JobParticles.push_back(jp);
            }
        }
    }

    for (auto it = g_JobParticles.begin(); it != g_JobParticles.end(); )
    {
        it->life += dt;
        if (it->life >= it->maxLife)
        {
            it = g_JobParticles.erase(it);
            continue;
        }
        it->x += it->vx * dt;
        it->y += it->vy * dt;
        it->vy += 45.0f * dt;
        float a = 1.0f - (it->life / it->maxLife);
        ImU32 c = (it->col & 0x00FFFFFF) | (static_cast<ImU32>(255 * a) << 24);
        dl->AddCircleFilled(ImVec2(it->x, it->y), it->size * a, c);
        ++it;
    }
}

static void RenderDeathUI()
{
    if (!g_DeadActive) return;

    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    float sw = io.DisplaySize.x;
    float sh = io.DisplaySize.y;
    uint32_t nowMs = GetTickCount();
    float t = static_cast<float>(nowMs) * 0.001f;
    float pulse = 0.55f + 0.45f * sinf(t * 3.2f);

    // Subtle pulsing crimson edge vignette
    ImU32 edgeCol = IM_COL32(185, 20, 35, static_cast<int>(55 * pulse));
    ImU32 edgeZero = IM_COL32(185, 20, 35, 0);
    float vig = 65.0f;
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(sw, vig), edgeCol, edgeCol, edgeZero, edgeZero);
    dl->AddRectFilledMultiColor(ImVec2(0, sh - vig), ImVec2(sw, sh), edgeZero, edgeZero, edgeCol, edgeCol);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(vig, sh), edgeCol, edgeZero, edgeZero, edgeCol);
    dl->AddRectFilledMultiColor(ImVec2(sw - vig, 0), ImVec2(sw, sh), edgeZero, edgeCol, edgeCol, edgeZero);

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    float cardW = 390.0f;
    float cardH = 110.0f;
    ImVec2 p0(sw * 0.5f - cardW * 0.5f, sh * 0.78f - cardH * 0.5f);
    ImVec2 p1(sw * 0.5f + cardW * 0.5f, sh * 0.78f + cardH * 0.5f);

    fg->AddRectFilled(p0, p1, IM_COL32(12, 10, 18, 232), 12.0f);
    fg->AddRect(p0, p1, IM_COL32(239, 68, 68, static_cast<int>(160 + 80 * pulse)), 12.0f, 0, 1.8f);

    uint32_t remSec = (g_DeadEndTick > nowMs) ? ((g_DeadEndTick - nowMs) / 1000) : 0;
    uint32_t mins = remSec / 60;
    uint32_t secs = remSec % 60;

    fg->AddText(ImVec2(p0.x + 18.0f, p0.y + 12.0f), IM_COL32(248, 113, 113, 255), "คุณกำลังบาดเจ็บสาหัส (ล้มสลบ)");
    const char* medBadge = g_DeadHasMedic ? "[มีแพทย์ออนไลน์]" : "[ไม่มีแพทย์ออนไลน์]";
    ImVec2 mbSz = ImGui::CalcTextSize(medBadge);
    fg->AddText(ImVec2(p1.x - mbSz.x - 16.0f, p0.y + 12.0f),
        g_DeadHasMedic ? IM_COL32(52, 211, 153, 255) : IM_COL32(251, 191, 36, 255), medBadge);

    char timerBuf[64];
    snprintf(timerBuf, sizeof(timerBuf), "เวลานับถอยหลัง: %02u:%02u", mins, secs);
    fg->AddText(ImVec2(p0.x + 18.0f, p0.y + 42.0f), IM_COL32(241, 245, 249, 255), timerBuf);

    if (g_DeadHasMedic)
    {
        if (g_DeadCalledMedic)
            fg->AddText(ImVec2(p0.x + 18.0f, p0.y + 74.0f), IM_COL32(52, 211, 153, 255), "ส่งสัญญาณเรียกแพทย์แล้ว — กรุณารอรับการช่วยเหลือ");
        else
            fg->AddText(ImVec2(p0.x + 18.0f, p0.y + 74.0f), IM_COL32(250, 204, 21, 255), "กด [G] เพื่อส่งสัญญาณเรียกแพทย์ฉุกเฉิน");
    }
    else
    {
        fg->AddText(ImVec2(p0.x + 18.0f, p0.y + 74.0f), IM_COL32(148, 163, 184, 255), "ไม่มีแพทย์ออนไลน์ — รอครบ 3 นาทีเพื่อกลับโรงพยาบาล");
    }
}

// -------------------------------------------------------------------------
// RakHook Setup
// -------------------------------------------------------------------------
static void InitRakHookIfReady()
{
    if (g_RakHookReady) return;
    static bool s_FixedOffset = false;
    if (!s_FixedOffset)
    {
        s_FixedOffset = true;
        // แก้บั๊ก RakHook 0.3DL-R1 ที่ใส่ rakclient_interface = 0x3c9 (ของจริงใน samp.dll 0.3DL-R1 คือ 0x2c)
        rh::versions.add_version(0xFDB60, {
            0x2aca24, // samp_info
            0x2c,     // rakclient_interface
            0x3a8a0,  // handle_rpc_packet
            0x37d90,  // alloc_packet
            0xdb6,    // offset_packets
            0x390c0,  // write_lock
            0x39100   // write_unlock
        });
    }
    static ULONGLONG s_LastFailLog = 0;
    static int s_FailLogCount = 0;
    if (!rh::initialize())
    {
        ULONGLONG now = GetTickCount64();
        if (s_FailLogCount < 6 && now - s_LastFailLog >= 2000)
        {
            s_LastFailLog = now;
            s_FailLogCount++;
            rh::versions.update();
            auto base = rh::versions.base();
            bool valid = rh::versions.valid();
            uintptr_t samp_info = (base && valid) ? *reinterpret_cast<uintptr_t*>(base + rh::versions.get().samp_info) : 0;
            uintptr_t rakclient = (samp_info) ? *reinterpret_cast<uintptr_t*>(samp_info + rh::versions.get().rakclient_interface) : 0;
            bool mh = rakhook::wrappers::minhook::initialize();
            LogMsg("rh::init FAIL #%d: base=%p valid=%d samp_info=%p rakclient=%p mh=%d",
                s_FailLogCount, (void*)base, (int)valid, (void*)samp_info, (void*)rakclient, (int)mh);
        }
        return;
    }
    LogMsg("rh::initialize() SUCCESS! samp.dll base=%p", GetModuleHandleA("samp.dll"));

    rh::on_receive_packet += [](Packet* p) -> bool {
        if (!p || !p->data || p->length == 0) return true;
        uint8_t pid = p->data[0];

        // ID_CONNECTION_REQUEST_ACCEPTED = 34
        if (pid == 34)
        {
            g_ServerAck = false;
            g_LastHelloTick = GetTickCount64();
            SendInvPacket(INV_C2S_HELLO);
            return true;
        }

        if (pid == VF_INV_PACKET_ID && p->length >= 2)
        {
            g_ServerAck = true;

            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            if (subId == INV_S2C_OPEN || subId == INV_S2C_SYNC)
            {
                std::lock_guard<std::mutex> lk(g_InvMutex);
                for (int i = 0; i < MAX_INV_SLOTS; ++i)
                {
                    uint16_t itemId = 0;
                    int32_t amt = 0;
                    bs.Read(itemId);
                    bs.Read(amt);
                    g_Slots[i].itemId = itemId;
                    g_Slots[i].amount = amt;
                }
                if (subId == INV_S2C_OPEN)
                {
                    LogMsg("[PKT] S2C_OPEN received (g_InvOpen was %d)", (int)g_InvOpen);
                    g_InvOpen = true;
                }
                else
                {
                    LogMsg("[PKT] S2C_SYNC received (g_InvOpen=%d)", (int)g_InvOpen);
                }
            }
            else if (subId == INV_S2C_CLOSE)
            {
                LogMsg("[PKT] S2C_CLOSE received");
                g_InvOpen = false;
            }
            else if (subId == INV_S2C_ITEMS)
            {
                auto readStr8 = [&bs]() -> std::string {
                    uint8_t len = 0;
                    if (!bs.Read(len) || len == 0) return "";
                    std::string out(len, '\0');
                    bs.Read(&out[0], len);
                    return out;
                };

                uint16_t count = 0;
                if (bs.Read(count))
                {
                    std::lock_guard<std::mutex> lk(g_InvMutex);
                    for (uint16_t k = 0; k < count; ++k)
                    {
                        uint16_t id = 0;
                        if (!bs.Read(id)) break;
                        std::string name = readStr8();
                        std::string desc = readStr8();
                        std::string icon = readStr8();
                        g_ItemRegistry[id] = { name, desc, icon };
                    }
                    LogMsg("[PKT] S2C_ITEMS synced %u items from server", count);
                }
            }
            return false;
        }

        if (pid == VF_HUD_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, show = 0;
            bs.Read(dummyPid);
            bs.Read(show);

            std::lock_guard<std::mutex> lk(g_InvMutex);
            g_Hud.active = (show != 0);
            if (g_Hud.active)
            {
                bs.Read(g_Hud.hp);
                bs.Read(g_Hud.armour);
                bs.Read(g_Hud.food);
                bs.Read(g_Hud.water);
            }
            return false;
        }

        if (pid == VF_SPEEDO_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, show = 0;
            bs.Read(dummyPid);
            bs.Read(show);

            std::lock_guard<std::mutex> lk(g_InvMutex);
            g_Speedo.active = (show != 0);
            if (g_Speedo.active)
            {
                bs.Read(g_Speedo.speed);
                bs.Read(g_Speedo.gear);
                bs.Read(g_Speedo.rpm);
                bs.Read(g_Speedo.fuel);
                bs.Read(g_Speedo.healthPct);
                bs.Read(g_Speedo.flags);

                uint8_t nameLen = 0;
                if (bs.Read(nameLen) && nameLen > 0)
                {
                    std::string vn(nameLen, '\0');
                    bs.Read(&vn[0], nameLen);
                    g_Speedo.vehName = vn;
                }
            }
            return false;
        }

        if (pid == VF_SHOP_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            std::lock_guard<std::mutex> lk(g_InvMutex);
            if (subId == SHOP_S2C_OPEN)
            {
                bs.Read(g_Shop.shopId);
                bs.Read(g_Shop.playerCash);

                uint8_t nameLen = 0;
                if (bs.Read(nameLen) && nameLen > 0)
                {
                    std::string sn(nameLen, '\0');
                    bs.Read(&sn[0], nameLen);
                    g_Shop.shopName = sn;
                }
                else
                {
                    g_Shop.shopName = "Vanfesta Shop";
                }

                uint16_t count = 0;
                bs.Read(count);
                g_Shop.items.clear();
                for (uint16_t k = 0; k < count; ++k)
                {
                    ShopItemEntry e{};
                    if (!bs.Read(e.itemId) || !bs.Read(e.price)) break;
                    g_Shop.items.push_back(e);
                }
                g_InvOpen = false;
                g_ShopOpen = true;
            }
            else if (subId == SHOP_S2C_CASH)
            {
                bs.Read(g_Shop.playerCash);
            }
            else if (subId == SHOP_S2C_CLOSE)
            {
                g_ShopOpen = false;
            }
            return false;
        }

        if (pid == VF_AUTH_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            std::lock_guard<std::mutex> lk(g_InvMutex);
            if (subId == AUTH_S2C_OPEN)
            {
                bs.Read(g_Auth.mode);
                g_Auth.username = readStr8();
                g_Auth.errMsg = readStr8();
                g_AuthLocalErr[0] = '\0';
                g_AuthOpen = true;
            }
            else if (subId == AUTH_S2C_CLOSE)
            {
                g_AuthOpen = false;
                g_AuthPassBuf[0] = '\0';
                g_AuthPass2Buf[0] = '\0';
                g_AuthLocalErr[0] = '\0';
            }
            return false;
        }

        if (pid == VF_ATM_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            std::lock_guard<std::mutex> lk(g_InvMutex);
            if (subId == ATM_S2C_OPEN)
            {
                bs.Read(g_Atm.cash);
                bs.Read(g_Atm.bank);
                g_Atm.username = readStr8();
                g_Atm.statusMsg.clear();
                g_Atm.statusOk = true;
                g_AtmOpen = true;
            }
            else if (subId == ATM_S2C_SYNC)
            {
                uint8_t ok = 0;
                bs.Read(g_Atm.cash);
                bs.Read(g_Atm.bank);
                bs.Read(ok);
                g_Atm.statusOk = (ok != 0);
                g_Atm.statusMsg = readStr8();
                g_AtmAmtBuf[0] = '\0';
            }
            else if (subId == ATM_S2C_CLOSE)
            {
                g_AtmOpen = false;
            }
            return false;
        }

        if (pid == VF_PROMPT_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, show = 0;
            bs.Read(dummyPid);
            bs.Read(show);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            std::lock_guard<std::mutex> lk(g_InvMutex);
            g_Prompt.active = (show != 0);
            if (g_Prompt.active)
            {
                bs.Read(g_Prompt.wx);
                bs.Read(g_Prompt.wy);
                bs.Read(g_Prompt.wz);
                g_Prompt.key   = readStr8();
                g_Prompt.title = readStr8();
                g_Prompt.hint  = readStr8();
            }
            return false;
        }

        if (pid == VF_GARAGE_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            std::lock_guard<std::mutex> lk(g_InvMutex);
            if (subId == GARAGE_S2C_OPEN)
            {
                g_Garage.garageName = readStr8();
                uint16_t count = 0;
                bs.Read(count);
                g_Garage.vehicles.clear();
                for (uint16_t k = 0; k < count; ++k)
                {
                    GarageVehEntry e{};
                    if (!bs.Read(e.vehDbId) || !bs.Read(e.model) || !bs.Read(e.stored) || !bs.Read(e.fuel) || !bs.Read(e.hpPct))
                        break;
                    e.plate = readStr8();
                    g_Garage.vehicles.push_back(e);
                }
                g_GarageSelIdx = g_Garage.vehicles.empty() ? -1 : 0;
                g_GarageSessionId++;
                g_GarageAnim = 0.0f;
                g_GarageOpen = true;
            }
            else if (subId == GARAGE_S2C_CLOSE)
            {
                g_GarageOpen = false;
            }
            return false;
        }

        if (pid == VF_DEALER_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            std::lock_guard<std::mutex> lk(g_InvMutex);
            if (subId == DEALER_S2C_OPEN)
            {
                bs.Read(g_Dealer.dealerId);
                bs.Read(g_Dealer.playerCash);
                g_Dealer.dealerName = readStr8();
                uint16_t count = 0;
                bs.Read(count);
                g_Dealer.vehicles.clear();
                for (uint16_t k = 0; k < count; ++k)
                {
                    DealerVehEntry e{};
                    if (!bs.Read(e.model) || !bs.Read(e.price)) break;
                    g_Dealer.vehicles.push_back(e);
                }
                g_DealerSelIdx = g_Dealer.vehicles.empty() ? -1 : 0;
                g_DealerColorIdx = 0;
                g_DealerSessionId++;
                g_DealerAnim = 0.0f;
                g_DealerOpen = true;
            }
            else if (subId == DEALER_S2C_CLOSE)
            {
                g_DealerOpen = false;
            }
            return false;
        }

        if (pid == VF_GACHA_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            std::lock_guard<std::mutex> lk(g_InvMutex);
            if (subId == GACHA_S2C_OPEN)
            {
                bs.Read(g_Gacha.gachaId);
                bs.Read(g_Gacha.costCash);
                bs.Read(g_Gacha.ticketItemId);
                bs.Read(g_Gacha.playerCash);
                bs.Read(g_Gacha.playerTickets);
                g_Gacha.gachaName = readStr8();
                uint16_t count = 0;
                bs.Read(count);
                g_Gacha.prizes.clear();
                for (uint16_t k = 0; k < count; ++k)
                {
                    GachaPrizeEntry e{};
                    if (!bs.Read(e.type) || !bs.Read(e.val) || !bs.Read(e.qty) || !bs.Read(e.rarity) || !bs.Read(e.pct10))
                        break;
                    e.label = readStr8();
                    e.iconFile = readStr8();
                    g_Gacha.prizes.push_back(e);
                }
                g_GachaReel.clear();
                g_GachaResultMsg.clear();
                g_GachaSpinning = false;
                g_GachaWaiting = false;
                g_GachaFxTimer = -1.0f;
                g_GachaParticles.clear();
                g_GachaSessionId++;
                g_GachaAnim = 0.0f;
                g_GachaOpen = true;
            }
            else if (subId == GACHA_S2C_RESULT)
            {
                uint8_t ok = 0;
                uint16_t winIdx = 0;
                bs.Read(ok);
                bs.Read(winIdx);
                bs.Read(g_Gacha.playerCash);
                bs.Read(g_Gacha.playerTickets);
                g_GachaResultMsg = readStr8();
                g_GachaWaiting = false;

                if (ok && !g_Gacha.prizes.empty())
                {
                    g_GachaWinIdx = (winIdx < g_Gacha.prizes.size()) ? static_cast<int>(winIdx) : 0;
                    g_GachaReel.clear();
                    int nPrizes = static_cast<int>(g_Gacha.prizes.size());
                    for (int r = 0; r < 44; ++r)
                    {
                        if (r == 36) g_GachaReel.push_back(g_GachaWinIdx);
                        else g_GachaReel.push_back((r * 7 + g_GachaSessionId) % nPrizes);
                    }
                    g_GachaSpinTime = 0.0f;
                    g_GachaFxTimer = -1.0f;
                    g_GachaSpinning = true;
                }
            }
            else if (subId == GACHA_S2C_CLOSE)
            {
                g_GachaOpen = false;
                g_GachaSpinning = false;
            }
            return false;
        }

        if (pid == VF_FACTION_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            std::lock_guard<std::mutex> lk(g_InvMutex);
            if (subId == FACTION_S2C_OPEN)
            {
                bs.Read(g_Faction.factionId);
                bs.Read(g_Faction.type);
                bs.Read(g_Faction.myRank);
                bs.Read(g_Faction.color);
                bs.Read(g_Faction.maxMembers);
                g_Faction.name = readStr8();

                uint8_t nNear = 0;
                bs.Read(nNear);
                g_Faction.nearby.clear();
                for (uint8_t k = 0; k < nNear; ++k)
                {
                    FactNearEntry e{};
                    if (!bs.Read(e.id) || !bs.Read(e.dist) || !bs.Read(e.cuffed)) break;
                    e.name = readStr8();
                    g_Faction.nearby.push_back(e);
                }

                uint8_t nMem = 0;
                bs.Read(nMem);
                g_Faction.members.clear();
                for (uint8_t k = 0; k < nMem; ++k)
                {
                    FactMemberEntry m{};
                    if (!bs.Read(m.id) || !bs.Read(m.rank)) break;
                    m.name = readStr8();
                    g_Faction.members.push_back(m);
                }
                g_FactionSessionId++;
                g_FactionAnim = 0.0f;
                g_FactionOpen = true;
            }
            else if (subId == FACTION_S2C_SEARCH)
            {
                bs.Read(g_Faction.searchTargetId);
                g_Faction.searchTargetName = readStr8();
                uint8_t cnt = 0;
                bs.Read(cnt);
                g_Faction.searchItems.clear();
                for (uint8_t k = 0; k < cnt; ++k)
                {
                    FactSearchEntry s{};
                    if (!bs.Read(s.slot) || !bs.Read(s.itemId) || !bs.Read(s.amt)) break;
                    s.name = readStr8();
                    g_Faction.searchItems.push_back(s);
                }
            }
            else if (subId == FACTION_S2C_CLOSE)
            {
                g_FactionOpen = false;
            }
            return false;
        }

        if (pid == VF_JOB_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            if (subId == JOB_S2C_START)
            {
                uint32_t durMs = 10000;
                uint8_t mode = 0;
                bs.Read(durMs);
                bs.Read(mode);
                g_JobTitle = readStr8();
                g_JobStartMs = GetTickCount();
                g_JobDurMs = durMs;
                g_JobMode = mode;
                g_JobWorking = true;
                g_JobCompleteFlashEnd = 0;
            }
            else if (subId == JOB_S2C_STOP)
            {
                g_JobWorking = false;
            }
            else if (subId == JOB_S2C_COMPLETE)
            {
                uint8_t qty = 1;
                bs.Read(qty);
                std::string in = readStr8();
                g_JobWorking = false;
                g_JobCompleteFlashEnd = GetTickCount() + 1400;
                char msg[96];
                snprintf(msg, sizeof(msg), "สำเร็จ! ได้รับ %s x%d", in.c_str(), qty);
                g_JobCompleteMsg = msg;

                ImGuiIO& io = ImGui::GetIO();
                float cx = io.DisplaySize.x * 0.5f;
                float cy = io.DisplaySize.y * 0.78f;
                for (int k = 0; k < 28; ++k)
                {
                    JobParticle jp{};
                    float ang = (static_cast<float>(k) / 28.0f) * 6.283185f;
                    float spd = 80.0f + static_cast<float>(rand() % 160);
                    jp.x = cx + static_cast<float>((rand() % 180) - 90);
                    jp.y = cy;
                    jp.vx = cosf(ang) * spd;
                    jp.vy = sinf(ang) * spd - 40.0f;
                    jp.life = 0.0f;
                    jp.maxLife = 0.75f + static_cast<float>(rand() % 30) * 0.01f;
                    jp.size = 3.0f + static_cast<float>(rand() % 30) * 0.1f;
                    jp.col = (k % 2) ? IM_COL32(52, 211, 153, 255) : IM_COL32(250, 204, 21, 255);
                    g_JobParticles.push_back(jp);
                }
            }
            return false;
        }

        if (pid == VF_DEATH_PACKET_ID && p->length >= 2)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, subId = 0;
            bs.Read(dummyPid);
            bs.Read(subId);
            if (subId == DEATH_S2C_STATE)
            {
                uint8_t isDead = 0, hasMed = 0, calledMed = 0;
                uint32_t remSec = 0;
                bs.Read(isDead);
                bs.Read(remSec);
                bs.Read(hasMed);
                bs.Read(calledMed);
                g_DeadActive = (isDead != 0);
                g_DeadEndTick = GetTickCount() + (remSec * 1000);
                g_DeadHasMedic = (hasMed != 0);
                g_DeadCalledMedic = (calledMed != 0);
            }
            return false;
        }

        if (pid == VF_NOTIFY_PACKET_ID && p->length >= 4)
        {
            RakNet::BitStream bs(p->data, p->length, false);
            uint8_t dummyPid = 0, type = 0;
            uint16_t durMs = 4200;
            bs.Read(dummyPid);
            bs.Read(type);
            bs.Read(durMs);

            auto readStr8 = [&bs]() -> std::string {
                uint8_t len = 0;
                if (!bs.Read(len) || len == 0) return "";
                std::string out(len, '\0');
                bs.Read(&out[0], len);
                return out;
            };

            NotifyToast toast{};
            toast.type = type;
            toast.duration = (durMs < 1200) ? 1.2f : (static_cast<float>(durMs) / 1000.0f);
            toast.age = 0.0f;
            toast.tag = readStr8();
            toast.msg = readStr8();
            if (toast.tag.empty()) toast.tag = "VANFESTA";

            std::lock_guard<std::mutex> lk(g_InvMutex);
            g_NotifyToasts.push_back(toast);
            if (g_NotifyToasts.size() > 8)
                g_NotifyToasts.erase(g_NotifyToasts.begin());
            return false;
        }

        return true;
    };

    g_RakHookReady = true;
}

// -------------------------------------------------------------------------
// Window & D3D9 Hooks
// -------------------------------------------------------------------------
static ULONGLONG g_LastWndProcTick = 0;
static bool g_WndProcGotLBtn = false;
static int  g_UiReopenWaitFrames = 0;
static int  g_UiReopenOffFrames  = 0;
static bool g_SavedInvOpen = false;
static bool g_SavedShopOpen = false;
static bool g_SavedAuthOpen = false;
static bool g_SavedAtmOpen  = false;

static void ScheduleUiReopen(int waitFrames)
{
    if (g_UiReopenOffFrames > 0) return;
    if (IsAnyUiOpen())
    {
        g_UiReopenWaitFrames = waitFrames;
    }
}

static LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_KEYDOWN || msg == WM_CHAR)
    {
        g_LastWndProcTick = GetTickCount64();
    }
    if (msg == WM_LBUTTONDOWN)
    {
        g_WndProcGotLBtn = true;
    }
    else if (msg == WM_LBUTTONUP)
    {
        g_WndProcGotLBtn = true;
    }
    // ล้างสถานะปุ่ม/เมาส์ ImGui เสมอเมื่อพับจอ (เสียโฟกัส) หรือสลับกลับเข้าเกม เพื่อกัน UI ค้างหลัง Alt+Tab
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && wParam == FALSE) || (msg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE))
    {
        if (g_ImGuiReady)
        {
            ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
            ImGuiIO& io = ImGui::GetIO();
            io.ClearInputKeys();
            io.AddMouseButtonEvent(0, false);
            io.AddMouseButtonEvent(1, false);
            io.AddMouseButtonEvent(2, false);
        }
        if (GetCapture() == hwnd) ReleaseCapture();
        ClipCursor(nullptr);
    }
    else if (msg == WM_SETFOCUS || (msg == WM_ACTIVATEAPP && wParam == TRUE))
    {
        if (g_ImGuiReady)
        {
            ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
            ImGuiIO& io = ImGui::GetIO();
            io.ClearInputKeys();
            io.AddMouseButtonEvent(0, false);
            io.AddMouseButtonEvent(1, false);
            io.AddMouseButtonEvent(2, false);
        }
        if (IsAnyUiOpen())
        {
            ClipCursor(nullptr);
            ScheduleUiReopen(15);
        }
    }

    // ล็อกเปิด-ปิดกระเป๋าเฉพาะปุ่ม F2 และร้านค้าเฉพาะปุ่ม N ใน ASI เท่านั้น (ไม่สนตอนพิมพ์แชท/Dialog/หน้า Login)
    if (msg == WM_KEYDOWN && !(lParam & 0x40000000) && !g_AuthOpen && !IsSampTyping())
    {
        if (wParam == VK_F2)
        {
            if (g_ShopOpen)
            {
                g_ShopOpen = false;
                SendShopClose();
            }
            else if (g_InvOpen)
            {
                g_InvOpen = false;
                SendInvPacket(INV_C2S_CLOSE);
            }
            else if (g_ServerAck)
            {
                SendInvPacket(INV_C2S_REQ_TOGGLE);
            }
            return TRUE;
        }

        if (wParam == 'N' && !g_InvOpen && !g_AtmOpen)
        {
            if (g_ShopOpen)
            {
                g_ShopOpen = false;
                SendShopClose();
                return TRUE;
            }
            else if (g_GarageOpen)
            {
                g_GarageOpen = false;
                SendGarageClose();
                return TRUE;
            }
            else if (g_DealerOpen)
            {
                g_DealerOpen = false;
                SendDealerClose();
                return TRUE;
            }
            else if (g_GachaOpen)
            {
                if (!g_GachaSpinning)
                {
                    g_GachaOpen = false;
                    SendGachaClose();
                }
                return TRUE;
            }
            else if (g_JobWorking)
            {
                SendJobCancel();
                return TRUE;
            }
            else if (g_ServerAck)
            {
                SendShopReqOpen();
                SendGarageReqOpen();
                SendDealerReqOpen();
                SendGachaReqOpen();
                SendJobStart();
                if (g_Prompt.active) return TRUE;
            }
        }

        if (wParam == 'X' && g_JobWorking && !IsAnyUiOpen())
        {
            SendJobCancel();
            return TRUE;
        }

        if (g_DeadActive && !IsAnyUiOpen())
        {
            if (wParam == 'G')
            {
                SendDeathAction(DEATH_C2S_CALL_MEDIC);
                return TRUE;
            }
            if (wParam == 'R')
            {
                SendDeathAction(DEATH_C2S_RESPAWN);
                return TRUE;
            }
        }

        if (wParam == 'Y' && !g_InvOpen && !g_ShopOpen && !g_GarageOpen)
        {
            if (g_AtmOpen)
            {
                g_AtmOpen = false;
                SendAtmClose();
                return TRUE;
            }
            else if (g_ServerAck && g_Prompt.active)
            {
                SendAtmReqOpen();
                return TRUE;
            }
            else if (g_ServerAck)
            {
                SendAtmReqOpen();
            }
        }

        if (wParam == 'H' && !g_InvOpen && !g_ShopOpen && !g_AtmOpen && !g_GarageOpen && !g_DealerOpen && !g_GachaOpen)
        {
            if (g_FactionOpen)
            {
                g_FactionOpen = false;
                SendFactionClose();
            }
            else if (g_ServerAck)
            {
                SendFactionReqOpen();
            }
            return TRUE;
        }
    }

    if (IsAnyUiOpen())
    {
        if (msg == WM_KEYDOWN && !(lParam & 0x40000000) && wParam == VK_F5)
        {
            ScheduleUiReopen(1);
            return TRUE;
        }

        if (msg == WM_KEYDOWN && wParam == VK_ESCAPE && !g_AuthOpen)
        {
            if (g_ShopOpen)   { g_ShopOpen = false; SendShopClose(); }
            if (g_InvOpen)    { g_InvOpen = false; SendInvPacket(INV_C2S_CLOSE); }
            if (g_AtmOpen)    { g_AtmOpen = false; SendAtmClose(); }
            if (g_GarageOpen) { g_GarageOpen = false; SendGarageClose(); }
            if (g_DealerOpen) { g_DealerOpen = false; SendDealerClose(); }
            if (g_GachaOpen && !g_GachaSpinning) { g_GachaOpen = false; SendGachaClose(); }
            if (g_FactionOpen) { g_FactionOpen = false; SendFactionClose(); }
            return TRUE;
        }

        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);

        switch (msg)
        {
            case WM_SETCURSOR:
            SetCursor(nullptr);
            return TRUE;

        case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN:
            case WM_RBUTTONUP:
            case WM_MBUTTONDOWN:
            case WM_MBUTTONUP:
            case WM_MOUSEWHEEL:
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_CHAR:
                return TRUE;
        }
    }
    return CallWindowProcA(g_OrigWndProc, hwnd, msg, wParam, lParam);
}

static BOOL WINAPI HookedSetCursorPos(int X, int Y)
{
    if (IsAnyUiOpen()) return TRUE;
    return g_OrigSetCursorPos(X, Y);
}

static HRESULT STDMETHODCALLTYPE HookedGetDeviceState(IDirectInputDevice8A* dev, DWORD cbData, LPVOID lpvData)
{
    HRESULT hr = g_OrigGetDeviceState(dev, cbData, lpvData);
    if (SUCCEEDED(hr) && IsAnyUiOpen() && lpvData)
    {
        // ล้างค่าเมาส์/คีย์บอร์ด DirectInput ของ GTA ขณะเปิดกระเป๋าหรือร้านค้า
        ZeroMemory(lpvData, cbData);
    }
    return hr;
}

static HRESULT APIENTRY HookedEndScene(IDirect3DDevice9* device)
{
    if (!g_ImGuiReady)
    {
        g_pDevice = device;
        D3DDEVICE_CREATION_PARAMETERS params{};
        if (SUCCEEDED(device->GetCreationParameters(&params)) && params.hFocusWindow)
        {
            g_hWnd = params.hFocusWindow;
            g_OrigWndProc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrA(g_hWnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookedWndProc))
            );

            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

            // โหลดฟอนต์ภาษาไทย (กำหนดเองได้ใน VanfestaInv\font.ttf หรือใช้ Tahoma/LeelawUI ของ Windows)
            const ImWchar* thaiRanges = io.Fonts->GetGlyphRangesThai();
            ImFont* font = nullptr;
            if (GetFileAttributesA("VanfestaInv\\font.ttf") != INVALID_FILE_ATTRIBUTES)
                font = io.Fonts->AddFontFromFileTTF("VanfestaInv\\font.ttf", 16.0f, nullptr, thaiRanges);
            else if (GetFileAttributesA("C:\\Windows\\Fonts\\tahoma.ttf") != INVALID_FILE_ATTRIBUTES)
                font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\tahoma.ttf", 16.0f, nullptr, thaiRanges);
            else if (GetFileAttributesA("C:\\Windows\\Fonts\\LeelawUI.ttf") != INVALID_FILE_ATTRIBUTES)
                font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\LeelawUI.ttf", 16.0f, nullptr, thaiRanges);

            if (!font) io.Fonts->AddFontDefault();

            // ฟอนต์ตัวใหญ่สำหรับตัวเลข Speed และ Gear บนเข็มไมล์
            if (GetFileAttributesA("C:\\Windows\\Fonts\\arialbd.ttf") != INVALID_FILE_ATTRIBUTES)
                g_BigFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\arialbd.ttf", 48.0f);
            else if (GetFileAttributesA("C:\\Windows\\Fonts\\tahomabd.ttf") != INVALID_FILE_ATTRIBUTES)
                g_BigFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\tahomabd.ttf", 48.0f);

            ApplyVanfestaStyle();
            ImGui_ImplWin32_Init(g_hWnd);
            ImGui_ImplDX9_Init(device);
            LoadAllIcons(device);

            g_ImGuiReady = true;
        }
    }

    InitRakHookIfReady();

    if (g_RakHookReady && !g_ServerAck)
    {
        ULONGLONG now = GetTickCount64();
        if (now - g_LastHelloTick >= 2000)
        {
            g_LastHelloTick = now;
            LogMsg("Sending INV_C2S_HELLO...");
            SendInvPacket(INV_C2S_HELLO);
        }
    }

    if (g_ImGuiReady)
    {
        WNDPROC curProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrA(g_hWnd, GWLP_WNDPROC));
        if (curProc == g_OrigWndProc && curProc != HookedWndProc)
        {
            SetWindowLongPtrA(g_hWnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookedWndProc));
            LogMsg("[WNDPROC] Restored HookedWndProc after game reset g_OrigWndProc (%p)", (void*)curProc);
        }

        // รี UI อัตโนมัติแบบปิดจริง 4 เฟรมแล้วเปิดกลับหลัง Alt+Tab / Reset (เหมือนกดปิด-เปิดใหม่เอง)
        if (g_UiReopenWaitFrames > 0)
        {
            g_UiReopenWaitFrames--;
            if (g_UiReopenWaitFrames == 0 && IsAnyUiOpen() && g_UiReopenOffFrames == 0)
            {
                g_SavedInvOpen = g_InvOpen;
                g_SavedShopOpen = g_ShopOpen;
                g_SavedAuthOpen = g_AuthOpen;
                g_SavedAtmOpen = g_AtmOpen;
                g_InvOpen = false;
                g_ShopOpen = false;
                g_AuthOpen = false;
                g_AtmOpen = false;
                g_UiReopenOffFrames = 4;
                LogMsg("[UI] Auto-reopen: temporarily closed UIs (inv=%d shop=%d auth=%d atm=%d)",
                    (int)g_SavedInvOpen, (int)g_SavedShopOpen, (int)g_SavedAuthOpen, (int)g_SavedAtmOpen);
            }
        }
        else if (g_UiReopenOffFrames > 0)
        {
            g_UiReopenOffFrames--;
            if (g_UiReopenOffFrames == 0)
            {
                if (g_SavedInvOpen) g_InvOpen = true;
                if (g_SavedShopOpen) g_ShopOpen = true;
                if (g_SavedAuthOpen) g_AuthOpen = true;
                if (g_SavedAtmOpen) g_AtmOpen = true;
                g_SavedInvOpen = g_SavedShopOpen = g_SavedAuthOpen = g_SavedAtmOpen = false;
                LogMsg("[UI] Auto-reopen: restored UIs");
            }
        }

        if (IsAnyUiOpen() && GetForegroundWindow() == g_hWnd)
        {
            ClipCursor(nullptr);
        }

        ImGuiIO& io = ImGui::GetIO();

        // รีเซ็ตสถานะ Popup / Selection / Mouse Capture ทุกครั้งที่เปิด-ปิดกระเป๋า
        if (g_InvOpen != g_PrevInvOpen)
        {
            g_PrevInvOpen = g_InvOpen;
            if (g_InvOpen)
            {
                g_SelSlot = -1;
                g_BagSessionId++;
                g_OpenAnim = 0.0f;
                g_SlotHoverAnim.fill(0.0f);
                g_SearchBuf[0] = '\0';
                LogMsg("[STATE] Inv OPENED (session=%d, WantCaptureMouse=%d, MouseDown0=%d, MouseDown1=%d)",
                    g_BagSessionId, (int)io.WantCaptureMouse, (int)io.MouseDown[0], (int)io.MouseDown[1]);
            }
            else
            {
                g_NeedEmptyFrame = true;
                SetCursor(nullptr);
                HWND cap = GetCapture();
                if (cap == g_hWnd) ReleaseCapture();
                io.ClearInputKeys();
                io.AddMouseButtonEvent(0, false);
                io.AddMouseButtonEvent(1, false);
                LogMsg("[STATE] Inv CLOSED (session=%d, prevCapture=%p, g_hWnd=%p)",
                    g_BagSessionId, (void*)cap, (void*)g_hWnd);
            }
        }

        if (g_ShopOpen != g_PrevShopOpen)
        {
            g_PrevShopOpen = g_ShopOpen;
            if (g_ShopOpen)
            {
                g_ShopSelIdx = g_Shop.items.empty() ? -1 : 0;
                g_ShopBuyQty = 1;
                g_ShopSessionId++;
                g_ShopAnim = 0.0f;
                g_ShopSearchBuf[0] = '\0';
                LogMsg("[STATE] Shop OPENED (session=%d)", g_ShopSessionId);
            }
            else if (!g_InvOpen && !g_AtmOpen && !g_AuthOpen)
            {
                g_NeedEmptyFrame = true;
                SetCursor(nullptr);
                if (GetCapture() == g_hWnd) ReleaseCapture();
                if (GetForegroundWindow() == g_hWnd && GetFocus() != g_hWnd) SetFocus(g_hWnd);
                io.ClearInputKeys();
                io.AddMouseButtonEvent(0, false);
                io.AddMouseButtonEvent(1, false);
                io.WantCaptureKeyboard = false;
                io.WantCaptureMouse = false;
                LogMsg("[STATE] Shop CLOSED (session=%d)", g_ShopSessionId);
            }
        }

        if (g_AuthOpen != g_PrevAuthOpen)
        {
            g_PrevAuthOpen = g_AuthOpen;
            if (g_AuthOpen)
            {
                g_AuthSessionId++;
                g_AuthAnim = 0.0f;
                g_AuthGender = 1;
            }
            else if (!g_InvOpen && !g_ShopOpen && !g_AtmOpen)
            {
                g_NeedEmptyFrame = true;
                SetCursor(nullptr);
                if (GetCapture() == g_hWnd) ReleaseCapture();
                io.ClearInputKeys();
                io.AddMouseButtonEvent(0, false);
                io.AddMouseButtonEvent(1, false);
            }
        }

        if (g_AtmOpen != g_PrevAtmOpen)
        {
            g_PrevAtmOpen = g_AtmOpen;
            if (g_AtmOpen)
            {
                g_AtmSessionId++;
                g_AtmAnim = 0.0f;
                g_AtmTab = 0;
                g_AtmAmtBuf[0] = '\0';
                g_AtmTargetBuf[0] = '\0';
                LogMsg("[STATE] Atm OPENED (session=%d)", g_AtmSessionId);
            }
            else if (!g_InvOpen && !g_ShopOpen && !g_AuthOpen)
            {
                g_NeedEmptyFrame = true;
                SetCursor(nullptr);
                if (GetCapture() == g_hWnd) ReleaseCapture();
                if (GetForegroundWindow() == g_hWnd && GetFocus() != g_hWnd) SetFocus(g_hWnd);
                io.ClearInputKeys();
                io.AddMouseButtonEvent(0, false);
                io.AddMouseButtonEvent(1, false);
                io.WantCaptureKeyboard = false;
                io.WantCaptureMouse = false;
                LogMsg("[STATE] Atm CLOSED (session=%d)", g_AtmSessionId);
            }
        }

        io.MouseDrawCursor = IsAnyUiOpen();

        HRESULT coop = device->TestCooperativeLevel();
        bool isMainBackBuffer = false;
        if (coop == D3D_OK && !g_RenderedThisFrame)
        {
            IDirect3DSurface9* rt = nullptr;
            IDirect3DSurface9* bb = nullptr;
            if (SUCCEEDED(device->GetRenderTarget(0, &rt)) && SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)))
            {
                isMainBackBuffer = (rt == bb);
            }
            if (rt) rt->Release();
            if (bb) bb->Release();
        }
        if (isMainBackBuffer)
        {
            g_RenderedThisFrame = true;
            if (IsAnyUiOpen() || g_Speedo.active || g_SpeedoAlpha > 0.01f || g_Hud.active || g_HudAlpha > 0.01f || g_Prompt.active || g_PromptAlpha > 0.01f)
            {
                g_NeedEmptyFrame = true;
                ImGui_ImplDX9_NewFrame();
                ImGui_ImplWin32_NewFrame();
                if (IsAnyUiOpen() && !IsIconic(g_hWnd))
                {
                    POINT pt{};
                    if (GetCursorPos(&pt) && ScreenToClient(g_hWnd, &pt))
                    {
                        io.AddMousePosEvent((float)pt.x, (float)pt.y);
                    }
                    if (GetForegroundWindow() == g_hWnd)
                    {
                        SetCursor(nullptr);
                        bool asyncL = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
                        if (!g_WndProcGotLBtn && asyncL != io.MouseDown[0])
                        {
                            io.AddMouseButtonEvent(0, asyncL);
                        }
                    }
                }
                ImGui::NewFrame();

                RenderHudUI();
                RenderGta6RadarUI();
                RenderPromptUI();
                RenderSpeedometerUI();
                RenderInventoryUI();
                RenderShopUI();
                RenderAuthUI();
                RenderAtmUI();
                RenderGarageUI();
                RenderDealerUI();
                RenderGachaUI();
                RenderFactionUI();
                RenderJobProgressUI();
                RenderDeathUI();
                RenderNotifyUI();

                ImGui::EndFrame();
                ImGui::Render();
                ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            }
            else if (g_NeedEmptyFrame)
            {
                // รัน 1 เฟรมว่างตอนปิดกระเป๋า เพื่อให้ ImGui ปิด Popup/Window ทั้งหมดและเคลียร์ WantCaptureMouse=0 ทันที
                g_NeedEmptyFrame = false;
                ImGui_ImplDX9_NewFrame();
                ImGui_ImplWin32_NewFrame();
                ImGui::NewFrame();
                ImGui::EndFrame();
            }
        }
    }

    return g_OrigEndScene(device);
}

static HRESULT APIENTRY HookedPresent(IDirect3DDevice9* device, CONST RECT* pSourceRect, CONST RECT* pDestRect, HWND hDestWindowOverride, CONST RGNDATA* pDirtyRegion)
{
    g_RenderedThisFrame = false;
    return g_OrigPresent(device, pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion);
}

static HRESULT APIENTRY HookedReset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* pPresentationParameters)
{
    g_RenderedThisFrame = false;
    LogMsg("[D3D9] HookedReset called (g_ImGuiReady=%d, fg=%p, hwnd=%p, wndproc=%p)",
        (int)g_ImGuiReady, (void*)GetForegroundWindow(), (void*)g_hWnd,
        (void*)GetWindowLongPtrA(g_hWnd, GWLP_WNDPROC));
    if (g_ImGuiReady) ImGui_ImplDX9_InvalidateDeviceObjects();
    HRESULT hr = g_OrigReset(device, pPresentationParameters);
    LogMsg("[D3D9] OrigReset hr=0x%08X (wndproc=%p, orig=%p, hook=%p)",
        (unsigned int)hr, (void*)GetWindowLongPtrA(g_hWnd, GWLP_WNDPROC), (void*)g_OrigWndProc, (void*)&HookedWndProc);
    if (SUCCEEDED(hr) && g_ImGuiReady)
    {
        g_WndProcGotLBtn = false;
        if (IsAnyUiOpen() && g_UiReopenOffFrames == 0)
        {
            g_UiReopenWaitFrames = 15;
        }
        ImGui_ImplDX9_CreateDeviceObjects();
        ImGuiIO& io = ImGui::GetIO();
        io.ClearInputKeys();
        io.AddMouseButtonEvent(0, false);
        io.AddMouseButtonEvent(1, false);
        io.AddMouseButtonEvent(2, false);
    }
    return hr;
}

static DWORD WINAPI InitThread(LPVOID)
{
    while (!GetModuleHandleA("d3d9.dll") || !GetModuleHandleA("samp.dll"))
        Sleep(100);

    // สร้าง Dummy D3D9 Device เพื่ออ่าน VTable ของ EndScene (42) และ Reset (16)
    WNDCLASSEXA wc{ sizeof(WNDCLASSEXA), CS_CLASSDC, DefWindowProcA, 0, 0, g_hModule, nullptr, nullptr, nullptr, nullptr, "VFDummyD3D9", nullptr };
    RegisterClassExA(&wc);
    HWND dummyHwnd = CreateWindowExA(0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);

    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (d3d)
    {
        D3DPRESENT_PARAMETERS d3dpp{};
        d3dpp.Windowed = TRUE;
        d3dpp.SwapEffect = D3DSWAPEFFECT_DISCARD;
        d3dpp.hDeviceWindow = dummyHwnd;

        IDirect3DDevice9* dummyDev = nullptr;
        if (SUCCEEDED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, dummyHwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &d3dpp, &dummyDev)) && dummyDev)
        {
            void** vtable = *reinterpret_cast<void***>(dummyDev);
            rakhook::wrappers::minhook::initialize();
            MH_CreateHook(vtable[42], reinterpret_cast<void*>(&HookedEndScene), reinterpret_cast<void**>(&g_OrigEndScene));
            MH_CreateHook(vtable[17], reinterpret_cast<void*>(&HookedPresent), reinterpret_cast<void**>(&g_OrigPresent));
            MH_CreateHook(vtable[16], reinterpret_cast<void*>(&HookedReset), reinterpret_cast<void**>(&g_OrigReset));
            MH_CreateHookApi(L"user32.dll", "SetCursorPos", reinterpret_cast<void*>(&HookedSetCursorPos), reinterpret_cast<void**>(&g_OrigSetCursorPos));

            // Hook DirectInput8 GetDeviceState เพื่อล็อกกล้อง/ตัวละครขณะเปิดกระเป๋า (ปลอดภัย 100%)
            IDirectInput8A* di = nullptr;
            if (SUCCEEDED(DirectInput8Create(g_hModule, DIRECTINPUT_VERSION, IID_IDirectInput8A, reinterpret_cast<void**>(&di), nullptr)) && di)
            {
                IDirectInputDevice8A* diMouse = nullptr;
                if (SUCCEEDED(di->CreateDevice(GUID_SysMouse, &diMouse, nullptr)) && diMouse)
                {
                    void** diVtable = *reinterpret_cast<void***>(diMouse);
                    MH_CreateHook(diVtable[9], reinterpret_cast<void*>(&HookedGetDeviceState), reinterpret_cast<void**>(&g_OrigGetDeviceState));
                    diMouse->Release();
                }
                di->Release();
            }

            MH_STATUS st = MH_EnableHook(MH_ALL_HOOKS);
            LogMsg("Hooks enabled (status=%d), EndScene=%p Reset=%p", (int)st, vtable[42], vtable[16]);
            dummyDev->Release();
        }
        d3d->Release();
    }

    DestroyWindow(dummyHwnd);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
        FILE* f = fopen("VanfestaInv.log", "w");
        if (f) { fprintf(f, "VanfestaInv.asi DLL_PROCESS_ATTACH\n"); fclose(f); }
        CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    }
    return TRUE;
}

