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
static ImFont* g_BigFont = nullptr;

static SpeedoState g_Speedo{};
static float g_SpeedoAlpha = 0.0f;
static float g_SmoothSpeed = 0.0f;
static float g_SmoothRpm   = 850.0f;
static float g_SmoothFuel  = 100.0f;
static float g_SmoothHp    = 100.0f;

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

        return true;
    };

    g_RakHookReady = true;
}

// -------------------------------------------------------------------------
// Window & D3D9 Hooks
// -------------------------------------------------------------------------
static LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    // ล็อกเปิด-ปิดกระเป๋าเฉพาะปุ่ม F2 เท่านั้น (ไม่สนกดค้าง repeat)
    if (msg == WM_KEYDOWN && wParam == VK_F2 && !(lParam & 0x40000000))
    {
        if (g_InvOpen)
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

    if (g_InvOpen)
    {
        if (msg == WM_KEYDOWN && wParam == VK_ESCAPE)
        {
            g_InvOpen = false;
            SendInvPacket(INV_C2S_CLOSE);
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
    if (g_InvOpen) return TRUE;
    return g_OrigSetCursorPos(X, Y);
}

static HRESULT STDMETHODCALLTYPE HookedGetDeviceState(IDirectInputDevice8A* dev, DWORD cbData, LPVOID lpvData)
{
    HRESULT hr = g_OrigGetDeviceState(dev, cbData, lpvData);
    if (SUCCEEDED(hr) && g_InvOpen && lpvData)
    {
        // ล้างค่าเมาส์/คีย์บอร์ด DirectInput ของ GTA ขณะเปิดกระเป๋า (กันกล้องหัน + กันตัวละครขยับ)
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

        io.MouseDrawCursor = g_InvOpen;

        if (g_InvOpen || g_Speedo.active || g_SpeedoAlpha > 0.01f)
        {
            g_NeedEmptyFrame = true;
            ImGui_ImplDX9_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            RenderSpeedometerUI();
            RenderInventoryUI();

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

    return g_OrigEndScene(device);
}

static HRESULT APIENTRY HookedReset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* pPresentationParameters)
{
    if (g_ImGuiReady) ImGui_ImplDX9_InvalidateDeviceObjects();
    HRESULT hr = g_OrigReset(device, pPresentationParameters);
    if (SUCCEEDED(hr) && g_ImGuiReady) ImGui_ImplDX9_CreateDeviceObjects();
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

