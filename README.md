# VanfestaInv ASI (PC 0.3DL-R1 ImGui Inventory)

ปลั๊กอิน `.asi` สำหรับ **Vanfesta Legacy (PC SA-MP 0.3DL-R1)** ใช้ Dear ImGui + RakHook คุยกับฝั่งเซิร์ฟเวอร์ (`open.mp` + `Pawn.RakNet`)

## ฟีเจอร์
- รองรับ **ภาษาไทย 100%** (โหลดฟอนต์ `VanfestaInv\font.ttf` หรือฟอนต์ `tahoma.ttf` / `LeelawUI.ttf` ของ Windows)
- **ลากวาง (Drag & Drop)** ย้าย/สลับ/รวมกองไอเท็มได้ทั้ง 36 ช่อง (6 Hotbar + 30 Grid)
- **ดับเบิลคลิก** เพื่อใช้งานไอเท็มทันที
- โหลดรูปไอคอน PNG จาก `VanfestaInv\icons\burger.png`, `water.png`, `money.png`
- เชื่อมต่ออัตโนมัติ: ถ้าผู้เล่นลง `VanfestaInv.asi` เซิร์ฟเวอร์จะเปิด ImGui ให้อัตโนมัติ, ถ้าไม่ได้ลงจะสลับกลับไปใช้ TXD เดิม

## วิธีติดตั้งในตัวเกม PC
1. ดาวน์โหลด `VanfestaInv.asi` จาก GitHub Actions Artifact
2. วาง `VanfestaInv.asi` ไว้ในโฟลเดอร์ตัวเกม (`gta_sa.exe`)
3. วางไอคอน PNG ไว้ใน `VanfestaInv\icons\` (`burger.png`, `water.png`, `money.png`)
