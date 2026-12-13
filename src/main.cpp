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
static IDirect3DTexture9* g_HudFrameTex      = nullptr;
static IDirect3DTexture9* g_HudFoodEmptyTex  = nullptr;
static IDirect3DTexture9* g_HudFoodFullTex   = nullptr;
static IDirect3DTexture9* g_HudWaterEmptyTex = nullptr;
static IDirect3DTexture9* g_HudWaterFullTex  = nullptr;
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

static bool IsAnyUiOpen() { return g_InvOpen || g_ShopOpen || g_AuthOpen; }

// Hook Typedefs
using EndScene_t       = HRESULT(APIENTRY*)(IDirect3DDevice9*);
using Reset_t          = HRESULT(APIENTRY*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using SetCursorPos_t   = BOOL(WINAPI*)(int, int);
using GetDeviceState_t = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8A*, DWORD, LPVOID);

static EndScene_t       g_OrigEndScene       = nullptr;
static Reset_t          g_OrigReset          = nullptr;
static SetCursorPos_t   g_OrigSetCursorPos   = nullptr;
static GetDeviceState_t g_OrigGetDeviceState = nullptr;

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
    if (!g_HudFrameTex)      g_HudFrameTex      = LoadPngTexture(device, "VanfestaInv\\icons\\hud_frame.png");
    if (!g_HudFoodEmptyTex)  g_HudFoodEmptyTex  = LoadPngTexture(device, "VanfestaInv\\icons\\hud_food_empty.png");
    if (!g_HudFoodFullTex)   g_HudFoodFullTex   = LoadPngTexture(device, "VanfestaInv\\icons\\hud_food_full.png");
    if (!g_HudWaterEmptyTex) g_HudWaterEmptyTex = LoadPngTexture(device, "VanfestaInv\\icons\\hud_water_empty.png");
    if (!g_HudWaterFullTex)  g_HudWaterFullTex  = LoadPngTexture(device, "VanfestaInv\\icons\\hud_water_full.png");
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

        // Item Thai Name (Bottom-Center)
        ImVec2 nameSz = ImGui::CalcTextSize(meta.name.c_str());
        float nameX = p0.x + (size.x - nameSz.x) * 0.5f;
        if (nameX < p0.x + 2.0f) nameX = p0.x + 2.0f;
        dl->AddText(ImVec2(nameX, p1.y - nameSz.y - 2.0f), IM_COL32(241, 245, 249, a255), meta.name.c_str());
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

    auto clamp01 = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };
    float k = (std::min)(1.0f, dt * 12.0f);
    g_HudSmoothHp    += (static_cast<float>(hudCopy.hp)     - g_HudSmoothHp)    * k;
    g_HudSmoothArm   += (static_cast<float>(hudCopy.armour) - g_HudSmoothArm)   * k;
    g_HudSmoothFood  += (static_cast<float>(hudCopy.food)   - g_HudSmoothFood)  * k;
    g_HudSmoothWater += (static_cast<float>(hudCopy.water)  - g_HudSmoothWater) * k;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    float s = vp->Size.y / 720.0f;
    if (s < 0.75f) s = 0.75f;
    if (s > 1.50f) s = 1.50f;

    // โครง HUD สไตล์ Vanfesta Legacy (ImGui Vector ล้วน คมชัด ไม่เพี้ยน ชิดซ้ายล่างสุด)
    const float padX   = 10.0f * s;
    const float padBot = 10.0f * s;
    const float totalH = 48.0f * s;
    const float baseY  = vp->Size.y - padBot - totalH;

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    int a255 = static_cast<int>(255.0f * g_HudAlpha);
    ImU32 panelBg  = IM_COL32(10, 18, 24, static_cast<int>(232.0f * g_HudAlpha));
    ImU32 trackBg  = IM_COL32(18, 30, 40, static_cast<int>(235.0f * g_HudAlpha));
    ImU32 rimCol   = IM_COL32(52, 211, 153, static_cast<int>(185.0f * g_HudAlpha));
    ImU32 steelCol = IM_COL32(148, 175, 192, static_cast<int>(190.0f * g_HudAlpha));

    // 1. ตราหกเหลี่ยมด้านซ้าย ("VF")
    float hexR  = 23.0f * s;
    float hexCx = padX + hexR;
    float hexCy = baseY + totalH * 0.5f;
    ImVec2 hexPts[6];
    for (int i = 0; i < 6; ++i)
    {
        float ang = (60.0f * i - 30.0f) * (3.14159265f / 180.0f);
        hexPts[i] = ImVec2(hexCx + cosf(ang) * hexR, hexCy + sinf(ang) * hexR);
    }
    dl->AddConvexPolyFilled(hexPts, 6, panelBg);
    dl->AddPolyline(hexPts, 6, rimCol, ImDrawFlags_Closed, 2.0f * s);
    ImVec2 vfSz = ImGui::CalcTextSize("VF");
    dl->AddText(ImGui::GetFont(), 15.0f * s,
        ImVec2(hexCx - vfSz.x * 0.5f * (15.0f * s / ImGui::GetFontSize()), hexCy - (7.5f * s)),
        IM_COL32(52, 211, 153, a255), "VF");

    // 2. กรอบชื่อเซิร์ฟ + หลอดเลือด & เกราะแบบเฉียง
    float barStartX = hexCx + hexR - (4.0f * s);
    float barMaxW   = 152.0f * s;
    float slant     = 8.0f * s;

    // แถบหัวข้อ VANFESTA LEGACY
    float titleH = 14.0f * s;
    ImVec2 titleQuad[4] = {
        ImVec2(barStartX, baseY + 2.0f * s),
        ImVec2(barStartX + barMaxW - 6.0f * s, baseY + 2.0f * s),
        ImVec2(barStartX + barMaxW - 6.0f * s - slant * 0.5f, baseY + 2.0f * s + titleH),
        ImVec2(barStartX, baseY + 2.0f * s + titleH)
    };
    dl->AddConvexPolyFilled(titleQuad, 4, panelBg);
    dl->AddPolyline(titleQuad, 4, steelCol, ImDrawFlags_Closed, 1.2f * s);
    dl->AddText(ImGui::GetFont(), 10.5f * s,
        ImVec2(barStartX + 8.0f * s, baseY + 3.5f * s),
        IM_COL32(226, 232, 240, a255), "VANFESTA LEGACY");

    auto drawSlantedBar = [&](float y, float h, float pct, ImU32 fillCol)
    {
        float frac = clamp01(pct / 100.0f);
        ImVec2 bgQuad[4] = {
            ImVec2(barStartX, y),
            ImVec2(barStartX + barMaxW, y),
            ImVec2(barStartX + barMaxW - slant, y + h),
            ImVec2(barStartX, y + h)
        };
        dl->AddConvexPolyFilled(bgQuad, 4, trackBg);

        if (frac > 0.005f)
        {
            float fw = barMaxW * frac;
            float fSlant = slant * frac;
            ImVec2 fillQuad[4] = {
                ImVec2(barStartX, y),
                ImVec2(barStartX + fw, y),
                ImVec2(barStartX + fw - fSlant, y + h),
                ImVec2(barStartX, y + h)
            };
            dl->AddConvexPolyFilled(fillQuad, 4, fillCol);
        }
        dl->AddPolyline(bgQuad, 4, steelCol, ImDrawFlags_Closed, 1.3f * s);
    };

    float hpY  = baseY + 18.0f * s;
    float hpH  = 11.5f * s;
    float armY = baseY + 33.0f * s;
    float armH = 7.5f  * s;

    ImU32 hpCol = (g_HudSmoothHp < 25.0f) ? IM_COL32(239, 68, 68, a255) : IM_COL32(234, 242, 42, a255);
    ImU32 armCol = IM_COL32(235, 245, 255, a255);
    drawSlantedBar(hpY, hpH, g_HudSmoothHp, hpCol);
    drawSlantedBar(armY, armH, g_HudSmoothArm, armCol);

    // 3. ไอคอนสามเหลี่ยมอาหาร (ชี้ขึ้น) และน้ำ (ชี้ลง/ขึ้น) แบบ ImGui Vector แท้ 100%
    auto drawTriangleMeter = [&](float cx, float y0, float y1, float halfW, float pct, ImU32 fillCol, bool pointUp, const char* tag)
    {
        float frac = clamp01(pct / 100.0f);
        ImVec2 p0, p1, p2;
        if (pointUp)
        {
            p0 = ImVec2(cx, y0);
            p1 = ImVec2(cx + halfW, y1);
            p2 = ImVec2(cx - halfW, y1);
        }
        else
        {
            p0 = ImVec2(cx - halfW, y0);
            p1 = ImVec2(cx + halfW, y0);
            p2 = ImVec2(cx, y1);
        }
        dl->AddTriangleFilled(p0, p1, p2, panelBg);

        if (frac > 0.005f)
        {
            if (pointUp)
            {
                float fillY = y1 - (y1 - y0) * frac;
                float hw = halfW * (1.0f - frac);
                ImVec2 q[4] = {
                    ImVec2(cx - hw, fillY),
                    ImVec2(cx + hw, fillY),
                    ImVec2(cx + halfW, y1),
                    ImVec2(cx - halfW, y1)
                };
                dl->AddConvexPolyFilled(q, 4, fillCol);
            }
            else
            {
                // สามเหลี่ยมชี้ลง เติมจากปลายแหลมด้านล่างขึ้นบน
                float fillY = y1 - (y1 - y0) * frac;
                float hw = halfW * frac;
                dl->AddTriangleFilled(
                    ImVec2(cx - hw, fillY),
                    ImVec2(cx + hw, fillY),
                    ImVec2(cx, y1),
                    fillCol);
            }
        }

        dl->AddTriangle(p0, p1, p2, steelCol, 1.8f * s);
        float textY = pointUp ? (y1 - 14.0f * s) : (y0 + 3.0f * s);
        ImVec2 tSz = ImGui::CalcTextSize(tag);
        float fontS = 10.0f * s;
        float scaleRatio = fontS / ImGui::GetFontSize();
        dl->AddText(ImGui::GetFont(), fontS,
            ImVec2(cx - tSz.x * 0.5f * scaleRatio, textY),
            IM_COL32(255, 255, 255, a255), tag);
    };

    float triY0 = baseY + 12.0f * s;
    float triY1 = baseY + totalH - 2.0f * s;
    float triHalfW = 19.0f * s;
    float foodCx  = barStartX + barMaxW + 20.0f * s;
    float waterCx = foodCx + 28.0f * s;

    // อาหาร: สามเหลี่ยมชี้ขึ้น สีส้มทอง / น้ำ: สามเหลี่ยมชี้ลง สีฟ้าใส (สลับฟันปลาเหมือนต้นฉบับ)
    drawTriangleMeter(foodCx,  triY0, triY1, triHalfW, g_HudSmoothFood,  IM_COL32(245, 158, 11, a255), true,  "F");
    drawTriangleMeter(waterCx, triY0, triY1, triHalfW, g_HudSmoothWater, IM_COL32(14, 165, 233, a255), false, "W");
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

        if (wParam == 'N' && !g_InvOpen)
        {
            if (g_ShopOpen)
            {
                g_ShopOpen = false;
                SendShopClose();
                return TRUE;
            }
            else if (g_ServerAck)
            {
                SendShopReqOpen();
            }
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
            if (g_ShopOpen) { g_ShopOpen = false; SendShopClose(); }
            if (g_InvOpen)  { g_InvOpen = false; SendInvPacket(INV_C2S_CLOSE); }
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
                g_InvOpen = false;
                g_ShopOpen = false;
                g_AuthOpen = false;
                g_UiReopenOffFrames = 4;
                LogMsg("[UI] Auto-reopen: temporarily closed UIs (inv=%d shop=%d auth=%d)",
                    (int)g_SavedInvOpen, (int)g_SavedShopOpen, (int)g_SavedAuthOpen);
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
                g_SavedInvOpen = g_SavedShopOpen = g_SavedAuthOpen = false;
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
            }
            else if (!g_InvOpen)
            {
                g_NeedEmptyFrame = true;
                SetCursor(nullptr);
                if (GetCapture() == g_hWnd) ReleaseCapture();
                io.ClearInputKeys();
                io.AddMouseButtonEvent(0, false);
                io.AddMouseButtonEvent(1, false);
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
            else if (!g_InvOpen && !g_ShopOpen)
            {
                g_NeedEmptyFrame = true;
                SetCursor(nullptr);
                if (GetCapture() == g_hWnd) ReleaseCapture();
                io.ClearInputKeys();
                io.AddMouseButtonEvent(0, false);
                io.AddMouseButtonEvent(1, false);
            }
        }

        io.MouseDrawCursor = IsAnyUiOpen();

        HRESULT coop = device->TestCooperativeLevel();
        if (coop == D3D_OK)
        {
            if (IsAnyUiOpen() || g_Speedo.active || g_SpeedoAlpha > 0.01f || g_Hud.active || g_HudAlpha > 0.01f)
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
                RenderSpeedometerUI();
                RenderInventoryUI();
                RenderShopUI();
                RenderAuthUI();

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

static HRESULT APIENTRY HookedReset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* pPresentationParameters)
{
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

