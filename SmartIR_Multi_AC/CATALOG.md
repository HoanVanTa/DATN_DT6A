# Danh mục cấu hình điều hòa

62 mục dựa trên mã nguồn. 60 mục có encoder qua API IRac trong cấu hình mặc định để thử khi mất remote. Không mục nào đã được kiểm chứng trên máy thật với bản đa hồ sơ này.

Dùng `catalog <hãng/model>` để tìm, rồi `setup start <ô> <id, hãng hoặc model> <tên máy>`. Ví dụ `catalog ARC480A5` tìm một mẫu Daikin đã có trong danh mục. Dùng `brand:daikin` nếu muốn cả hãng, vì `daikin` là ID của một mẫu. Mục chỉ học cần remote; nếu không có encoder chung, hồ sơ phát lại RAW đúng mẫu đã thu. Lệnh `catalog` trên ESP trả `native_supported` theo bản build thực tế.

Model trong bảng là gợi ý từ nguồn, không xác định duy nhất từ tên hãng. Ví dụ Funiki RG10B đã được quan sát ở bộ của người dùng, không áp dụng cho mọi Funiki.

| ID | Hãng/OEM | Gợi ý mẫu | Giao thức | Mã model có thể nhập | Cách dùng | Nguồn |
|---|---|---|---|---|---|---|
| `funiki_rg10b` | Funiki | RG10B(E)/BGEF: user's observed COOLIX | `COOLIX` | `RG10B`, `RG10B(E)`, `RG10B(E)/BGEF` | Học / thử | [ir_Coolix.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Coolix.h) |
| `coolix` | Midea/Beko/OEM | COOLIX 24-bit; identify from original remote | `COOLIX` | — | Học / thử | [ir_Coolix.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Coolix.h) |
| `midea` | Midea | MIDEA 48-bit; not interchangeable with COOLIX | `MIDEA` | — | Học / thử | [ir_Midea.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Midea.h) |
| `daikin` | Daikin | ARC433/ARC466 standard DAIKIN | `DAIKIN` | — | Học / thử | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `daikin2` | Daikin | ARC477A1 / DAIKIN2 | `DAIKIN2` | `ARC477A1` | Học / thử | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `daikin128` | Daikin | BRC52B63 / DAIKIN128 | `DAIKIN128` | `BRC52B63` | Học / thử | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `daikin152` | Daikin | ARC480A5 / ARC480A36 / DAIKIN152 | `DAIKIN152` | `ARC480A5`, `ARC480A36` | Học / thử | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `daikin160` | Daikin | ARC423A5 / DAIKIN160 | `DAIKIN160` | `ARC423A5` | Học / thử | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `daikin176` | Daikin | BRC4C151 / DAIKIN176 | `DAIKIN176` | `BRC4C151` | Học / thử | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `daikin216` | Daikin | ARC433B69 / ARC484A4 | `DAIKIN216` | `ARC433B69`, `ARC484A4` | Học / thử | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `daikin312` | Daikin | ARC466A67 / DAIKIN312 | `DAIKIN312` | `ARC466A67` | Chỉ học | [ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h) |
| `panasonic_lke` | Panasonic | Panasonic LKE | `PANASONIC_AC` | `LKE` | Học / thử | [ir_Panasonic.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Panasonic.h) |
| `panasonic_nke` | Panasonic | Panasonic NKE | `PANASONIC_AC` | `NKE` | Học / thử | [ir_Panasonic.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Panasonic.h) |
| `panasonic_dke` | Panasonic | Panasonic DKE/PKR | `PANASONIC_AC` | `DKE`, `PKR` | Học / thử | [ir_Panasonic.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Panasonic.h) |
| `panasonic_jke` | Panasonic | Panasonic JKE | `PANASONIC_AC` | `JKE` | Học / thử | [ir_Panasonic.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Panasonic.h) |
| `panasonic_ckp` | Panasonic | Panasonic CKP | `PANASONIC_AC` | `CKP` | Học / thử | [ir_Panasonic.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Panasonic.h) |
| `panasonic_rkr` | Panasonic | Panasonic RKR | `PANASONIC_AC` | `RKR` | Học / thử | [ir_Panasonic.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Panasonic.h) |
| `panasonic32` | Panasonic | PANASONIC_AC32; power is differential | `PANASONIC_AC32` | — | Học / thử | [ir_Panasonic.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Panasonic.h) |
| `toshiba` | Toshiba | TOSHIBA_AC generic A; model detection from remote | `TOSHIBA_AC` | — | Học / thử | [ir_Toshiba.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Toshiba.h) |
| `toshiba_generic_b` | Toshiba | WA-TH03A/WA-TH04A generic B variant | `TOSHIBA_AC` | `WA-TH03A`, `WA-TH04A` | Học / thử | [ir_Toshiba.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Toshiba.h) |
| `carrier_toshiba` | Carrier | 42NQV025/035/050/060M2; TOSHIBA_AC | `TOSHIBA_AC` | `42NQV025M2`, `42NQV035M2`, `42NQV050M2`, `42NQV060M2` | Học / thử | [ir_Toshiba.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Toshiba.h) |
| `carrier64` | Carrier/Surrey | CARRIER_AC64; identify exact model | `CARRIER_AC64` | — | Học / thử | [ir_Carrier.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Carrier.h) |
| `mitsubishi_electric` | Mitsubishi Electric | MITSUBISHI_AC | `MITSUBISHI_AC` | — | Học / thử | [ir_Mitsubishi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Mitsubishi.h) |
| `mitsubishi112` | Mitsubishi Electric | MITSUBISHI112 variant | `MITSUBISHI112` | — | Học / thử | [ir_Mitsubishi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Mitsubishi.h) |
| `mitsubishi136` | Mitsubishi Electric | MITSUBISHI136 variant | `MITSUBISHI136` | — | Học / thử | [ir_Mitsubishi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Mitsubishi.h) |
| `mitsubishi_heavy88` | Mitsubishi Heavy | MITSUBISHI_HEAVY_88 | `MITSUBISHI_HEAVY_88` | — | Học / thử | [ir_MitsubishiHeavy.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_MitsubishiHeavy.h) |
| `mitsubishi_heavy152` | Mitsubishi Heavy | MITSUBISHI_HEAVY_152 | `MITSUBISHI_HEAVY_152` | — | Học / thử | [ir_MitsubishiHeavy.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_MitsubishiHeavy.h) |
| `lg_6711` | LG | 6711A20083V / LG protocol | `LG` | `6711A20083V` | Học / thử | [ir_LG.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_LG.h) |
| `lg_akb752` | LG | AKB75215403 / LG2 | `LG2` | `AKB75215403` | Học / thử | [ir_LG.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_LG.h) |
| `lg_akb749` | LG | AKB74955603 / LG2 | `LG2` | `AKB74955603` | Học / thử | [ir_LG.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_LG.h) |
| `lg_akb737` | LG | AKB73757604 / LG2 | `LG2` | `AKB73757604` | Học / thử | [ir_LG.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_LG.h) |
| `samsung` | Samsung | SAMSUNG_AC; uses previous power state | `SAMSUNG_AC` | — | Học / thử | [ir_Samsung.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Samsung.h) |
| `sharp_a907` | Sharp | A907 | `SHARP_AC` | `A907` | Học / thử | [ir_Sharp.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Sharp.h) |
| `sharp_a705` | Sharp | A705 | `SHARP_AC` | `A705` | Học / thử | [ir_Sharp.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Sharp.h) |
| `sharp_a903` | Sharp | A903 | `SHARP_AC` | `A903` | Học / thử | [ir_Sharp.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Sharp.h) |
| `gree_yaw1f` | Gree | YAW1F | `GREE` | `YAW1F` | Học / thử | [ir_Gree.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Gree.h) |
| `gree_ybofb` | Gree | YBOFB/YAPOF3 | `GREE` | `YBOFB`, `YAPOF3` | Học / thử | [ir_Gree.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Gree.h) |
| `gree_yx1fsf` | Gree | YX1FSF | `GREE` | `YX1FSF` | Học / thử | [ir_Gree.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Gree.h) |
| `haier` | Haier | HAIER_AC | `HAIER_AC` | — | Học / thử | [ir_Haier.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Haier.h) |
| `haier_yrw02` | Haier | HAIER_AC_YRW02 | `HAIER_AC_YRW02` | `YRW02` | Học / thử | [ir_Haier.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Haier.h) |
| `haier160` | Haier | HAIER_AC160 | `HAIER_AC160` | — | Học / thử | [ir_Haier.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Haier.h) |
| `haier176` | Haier | V9014557 setting A / HAIER_AC176 | `HAIER_AC176` | `V9014557` | Học / thử | [ir_Haier.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Haier.h) |
| `haier176_b` | Haier | V9014557 setting B / HAIER_AC176 | `HAIER_AC176` | `V9014557` | Học / thử | [ir_Haier.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Haier.h) |
| `hitachi` | Hitachi | HITACHI_AC | `HITACHI_AC` | — | Học / thử | [ir_Hitachi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Hitachi.h) |
| `hitachi1` | Hitachi | R-LT0541-HTA setting A / HITACHI_AC1 | `HITACHI_AC1` | `R-LT0541-HTA` | Học / thử | [ir_Hitachi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Hitachi.h) |
| `hitachi1_b` | Hitachi | R-LT0541-HTA setting B / HITACHI_AC1 | `HITACHI_AC1` | `R-LT0541-HTA` | Học / thử | [ir_Hitachi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Hitachi.h) |
| `hitachi264` | Hitachi | HITACHI_AC264 | `HITACHI_AC264` | — | Học / thử | [ir_Hitachi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Hitachi.h) |
| `hitachi296` | Hitachi | HITACHI_AC296 | `HITACHI_AC296` | — | Học / thử | [ir_Hitachi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Hitachi.h) |
| `hitachi344` | Hitachi | HITACHI_AC344 | `HITACHI_AC344` | — | Học / thử | [ir_Hitachi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Hitachi.h) |
| `hitachi424` | Hitachi | HITACHI_AC424 | `HITACHI_AC424` | — | Học / thử | [ir_Hitachi.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Hitachi.h) |
| `fujitsu_arrah2e` | Fujitsu | ARRAH2E family; choose exact remote model | `FUJITSU_AC` | `ARRAH2E` | Học / thử | [ir_Fujitsu.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Fujitsu.h) |
| `fujitsu_ardb1` | Fujitsu | ARDB1 family | `FUJITSU_AC` | `ARDB1` | Học / thử | [ir_Fujitsu.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Fujitsu.h) |
| `fujitsu_arreb1e` | Fujitsu | ARREB1E family | `FUJITSU_AC` | `ARREB1E` | Học / thử | [ir_Fujitsu.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Fujitsu.h) |
| `tcl112` | TCL | TAC-09CHSD / TCL112AC | `TCL112AC` | `TAC-09CHSD` | Học / thử | [ir_Tcl.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Tcl.h) |
| `tcl_gz055` | TCL/Teknopoint | GZ-055B-E1 / Allegro SSA-09H | `TCL112AC` | `GZ-055B-E1`, `SSA-09H` | Học / thử | [ir_Tcl.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Tcl.h) |
| `electrolux_tcl` | Electrolux | EACM CL/N3; TCL family | `TCL112AC` | `EACM CL/N3` | Học / thử | [ir_Tcl.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Tcl.h) |
| `electrolux_electra` | Electrolux | YKR-H/531E; ELECTRA_AC | `ELECTRA_AC` | `YKR-H/531E` | Học / thử | [ir_Electra.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Electra.h) |
| `kelon168` | Hisense/Kelon | KELON168 / DG11R2-01 | `KELON168` | `DG11R2-01` | Chỉ học | [ir_Kelon.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Kelon.h) |
| `kelon` | Hisense/Kelon | KELON variant; confirm exact remote | `KELON` | — | Học / thử | [ir_Kelon.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Kelon.h) |
| `electra` | Electra/AUX | ELECTRA_AC; identify actual remote | `ELECTRA_AC` | — | Học / thử | [ir_Electra.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Electra.h) |
| `whirlpool` | Whirlpool | DG11J13A / DG11J1-04; power toggle | `WHIRLPOOL_AC` | `DG11J13A`, `DG11J1-04` | Học / thử | [ir_Whirlpool.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Whirlpool.h) |
| `whirlpool191` | Whirlpool | DG11J191; power toggle | `WHIRLPOOL_AC` | `DG11J191` | Học / thử | [ir_Whirlpool.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Whirlpool.h) |
