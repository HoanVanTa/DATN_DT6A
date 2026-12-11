#include "profile_catalog.h"
#include "src/IRremoteESP8266/IRremoteESP8266.h"
#include "src/IRremoteESP8266/IRsend.h"
#include <ctype.h>
namespace smartir {
// Catalog entries are library-backed candidates, not physically verified devices.
// All protocol/model identifiers below are from IRremoteESP8266 2.9.0 headers.
static const CatalogEntry entries[] = {
 {"funiki_rg10b", "Funiki", "RG10B(E)/BGEF: user's observed COOLIX", COOLIX, -1, 0, "ir_Coolix.h"},
 {"coolix", "Midea/Beko/OEM", "COOLIX 24-bit; identify from original remote", COOLIX, -1, 0, "ir_Coolix.h"},
 {"midea", "Midea", "MIDEA 48-bit; not interchangeable with COOLIX", MIDEA, -1, 0, "ir_Midea.h"},
 {"daikin", "Daikin", "ARC433/ARC466 standard DAIKIN", DAIKIN, -1, 0, "ir_Daikin.h"},
 {"daikin2", "Daikin", "ARC477A1 / DAIKIN2", DAIKIN2, -1, 0, "ir_Daikin.h"},
 {"daikin128", "Daikin", "BRC52B63 / DAIKIN128", DAIKIN128, -1, 0, "ir_Daikin.h"},
 {"daikin152", "Daikin", "ARC480A5 / ARC480A36 / DAIKIN152", DAIKIN152, -1, 0, "ir_Daikin.h"},
 {"daikin160", "Daikin", "ARC423A5 / DAIKIN160", DAIKIN160, -1, 0, "ir_Daikin.h"},
 {"daikin176", "Daikin", "BRC4C151 / DAIKIN176", DAIKIN176, -1, 0, "ir_Daikin.h"},
 {"daikin216", "Daikin", "ARC433B69 / ARC484A4", DAIKIN216, -1, 0, "ir_Daikin.h"},
 {"daikin312", "Daikin", "ARC466A67 / DAIKIN312", DAIKIN312, -1, 0, "ir_Daikin.h"},
 {"panasonic_lke", "Panasonic", "Panasonic LKE", PANASONIC_AC, kPanasonicLke, 0, "ir_Panasonic.h"},
 {"panasonic_nke", "Panasonic", "Panasonic NKE", PANASONIC_AC, kPanasonicNke, 0, "ir_Panasonic.h"},
 {"panasonic_dke", "Panasonic", "Panasonic DKE/PKR", PANASONIC_AC, kPanasonicDke, 0, "ir_Panasonic.h"},
 {"panasonic_jke", "Panasonic", "Panasonic JKE", PANASONIC_AC, kPanasonicJke, 0, "ir_Panasonic.h"},
 {"panasonic_ckp", "Panasonic", "Panasonic CKP", PANASONIC_AC, kPanasonicCkp, 1, "ir_Panasonic.h"},
 {"panasonic_rkr", "Panasonic", "Panasonic RKR", PANASONIC_AC, kPanasonicRkr, 0, "ir_Panasonic.h"},
 {"panasonic32", "Panasonic", "PANASONIC_AC32; power is differential", PANASONIC_AC32, -1, 1, "ir_Panasonic.h"},
 {"toshiba", "Toshiba", "TOSHIBA_AC generic A; model detection from remote", TOSHIBA_AC, kToshibaGenericRemote_A, 0, "ir_Toshiba.h"},
 {"toshiba_generic_b", "Toshiba", "WA-TH03A/WA-TH04A generic B variant", TOSHIBA_AC, kToshibaGenericRemote_B, 0, "ir_Toshiba.h"},
 {"carrier_toshiba", "Carrier", "42NQV025/035/050/060M2; TOSHIBA_AC", TOSHIBA_AC, kToshibaGenericRemote_A, 0, "ir_Toshiba.h"},
 {"carrier64", "Carrier/Surrey", "CARRIER_AC64; identify exact model", CARRIER_AC64, -1, 0, "ir_Carrier.h"},
 {"mitsubishi_electric", "Mitsubishi Electric", "MITSUBISHI_AC", MITSUBISHI_AC, -1, 0, "ir_Mitsubishi.h"},
 {"mitsubishi112", "Mitsubishi Electric", "MITSUBISHI112 variant", MITSUBISHI112, -1, 0, "ir_Mitsubishi.h"},
 {"mitsubishi136", "Mitsubishi Electric", "MITSUBISHI136 variant", MITSUBISHI136, -1, 0, "ir_Mitsubishi.h"},
 {"mitsubishi_heavy88", "Mitsubishi Heavy", "MITSUBISHI_HEAVY_88", MITSUBISHI_HEAVY_88, -1, 0, "ir_MitsubishiHeavy.h"},
 {"mitsubishi_heavy152", "Mitsubishi Heavy", "MITSUBISHI_HEAVY_152", MITSUBISHI_HEAVY_152, -1, 0, "ir_MitsubishiHeavy.h"},
 {"lg_6711", "LG", "6711A20083V / LG protocol", LG, LG6711A20083V, 0, "ir_LG.h"},
 {"lg_akb752", "LG", "AKB75215403 / LG2", LG2, AKB75215403, 0, "ir_LG.h"},
 {"lg_akb749", "LG", "AKB74955603 / LG2", LG2, AKB74955603, 0, "ir_LG.h"},
 {"lg_akb737", "LG", "AKB73757604 / LG2", LG2, AKB73757604, 0, "ir_LG.h"},
 {"samsung", "Samsung", "SAMSUNG_AC; uses previous power state", SAMSUNG_AC, -1, 1, "ir_Samsung.h"},
 {"sharp_a907", "Sharp", "A907", SHARP_AC, A907, 1, "ir_Sharp.h"},
 {"sharp_a705", "Sharp", "A705", SHARP_AC, A705, 1, "ir_Sharp.h"},
 {"sharp_a903", "Sharp", "A903", SHARP_AC, A903, 1, "ir_Sharp.h"},
 {"gree_yaw1f", "Gree", "YAW1F", GREE, YAW1F, 0, "ir_Gree.h"},
 {"gree_ybofb", "Gree", "YBOFB/YAPOF3", GREE, YBOFB, 0, "ir_Gree.h"},
 {"gree_yx1fsf", "Gree", "YX1FSF", GREE, YX1FSF, 0, "ir_Gree.h"},
 {"haier", "Haier", "HAIER_AC", HAIER_AC, -1, 0, "ir_Haier.h"},
 {"haier_yrw02", "Haier", "HAIER_AC_YRW02", HAIER_AC_YRW02, -1, 0, "ir_Haier.h"},
 {"haier160", "Haier", "HAIER_AC160", HAIER_AC160, -1, 0, "ir_Haier.h"},
 {"haier176", "Haier", "V9014557 setting A / HAIER_AC176", HAIER_AC176, V9014557_A, 0, "ir_Haier.h"},
 {"haier176_b", "Haier", "V9014557 setting B / HAIER_AC176", HAIER_AC176, V9014557_B, 0, "ir_Haier.h"},
 {"hitachi", "Hitachi", "HITACHI_AC", HITACHI_AC, -1, 0, "ir_Hitachi.h"},
 {"hitachi1", "Hitachi", "R-LT0541-HTA setting A / HITACHI_AC1", HITACHI_AC1, R_LT0541_HTA_A, 1, "ir_Hitachi.h"},
 {"hitachi1_b", "Hitachi", "R-LT0541-HTA setting B / HITACHI_AC1", HITACHI_AC1, R_LT0541_HTA_B, 1, "ir_Hitachi.h"},
 {"hitachi264", "Hitachi", "HITACHI_AC264", HITACHI_AC264, -1, 0, "ir_Hitachi.h"},
 {"hitachi296", "Hitachi", "HITACHI_AC296", HITACHI_AC296, -1, 0, "ir_Hitachi.h"},
 {"hitachi344", "Hitachi", "HITACHI_AC344", HITACHI_AC344, -1, 0, "ir_Hitachi.h"},
 {"hitachi424", "Hitachi", "HITACHI_AC424", HITACHI_AC424, -1, 0, "ir_Hitachi.h"},
 {"fujitsu_arrah2e", "Fujitsu", "ARRAH2E family; choose exact remote model", FUJITSU_AC, ARRAH2E, 0, "ir_Fujitsu.h"},
 {"fujitsu_ardb1", "Fujitsu", "ARDB1 family", FUJITSU_AC, ARDB1, 0, "ir_Fujitsu.h"},
 {"fujitsu_arreb1e", "Fujitsu", "ARREB1E family", FUJITSU_AC, ARREB1E, 0, "ir_Fujitsu.h"},
 {"tcl112", "TCL", "TAC-09CHSD / TCL112AC", TCL112AC, TAC09CHSD, 0, "ir_Tcl.h"},
 {"tcl_gz055", "TCL/Teknopoint", "GZ-055B-E1 / Allegro SSA-09H", TCL112AC, GZ055BE1, 0, "ir_Tcl.h"},
 {"electrolux_tcl", "Electrolux", "EACM CL/N3; TCL family", TCL112AC, TAC09CHSD, 0, "ir_Tcl.h"},
 {"electrolux_electra", "Electrolux", "YKR-H/531E; ELECTRA_AC", ELECTRA_AC, -1, 0, "ir_Electra.h"},
 {"kelon168", "Hisense/Kelon", "KELON168 / DG11R2-01", KELON168, -1, 0, "ir_Kelon.h"},
 {"kelon", "Hisense/Kelon", "KELON variant; confirm exact remote", KELON, -1, 1, "ir_Kelon.h"},
 {"electra", "Electra/AUX", "ELECTRA_AC; identify actual remote", ELECTRA_AC, -1, 0, "ir_Electra.h"},
 {"whirlpool", "Whirlpool", "DG11J13A / DG11J1-04; power toggle", WHIRLPOOL_AC, DG11J13A, 1, "ir_Whirlpool.h"},
 {"whirlpool191", "Whirlpool", "DG11J191; power toggle", WHIRLPOOL_AC, DG11J191, 1, "ir_Whirlpool.h"},
};
// Exact model aliases from the source hints, not fuzzy matches against prose.
// Separate alternatives with '|'. Punctuation/case in a model label can vary.
static const struct { const char *id, *models; } modelAliases[] = {
 {"funiki_rg10b", "RG10B|RG10B(E)|RG10B(E)/BGEF"},
 {"daikin2", "ARC477A1"},
 {"daikin128", "BRC52B63"},
 {"daikin152", "ARC480A5|ARC480A36"},
 {"daikin160", "ARC423A5"},
 {"daikin176", "BRC4C151"},
 {"daikin216", "ARC433B69|ARC484A4"},
 {"daikin312", "ARC466A67"},
 {"panasonic_lke", "LKE"}, {"panasonic_nke", "NKE"},
 {"panasonic_dke", "DKE|PKR"}, {"panasonic_jke", "JKE"},
 {"panasonic_ckp", "CKP"}, {"panasonic_rkr", "RKR"},
 {"toshiba_generic_b", "WA-TH03A|WA-TH04A"},
 {"carrier_toshiba", "42NQV025M2|42NQV035M2|42NQV050M2|42NQV060M2"},
 {"lg_6711", "6711A20083V"}, {"lg_akb752", "AKB75215403"},
 {"lg_akb749", "AKB74955603"}, {"lg_akb737", "AKB73757604"},
 {"sharp_a907", "A907"}, {"sharp_a705", "A705"}, {"sharp_a903", "A903"},
 {"gree_yaw1f", "YAW1F"}, {"gree_ybofb", "YBOFB|YAPOF3"},
 {"gree_yx1fsf", "YX1FSF"}, {"haier_yrw02", "YRW02"},
 {"haier176", "V9014557"}, {"haier176_b", "V9014557"},
 {"hitachi1", "R-LT0541-HTA"}, {"hitachi1_b", "R-LT0541-HTA"},
 {"fujitsu_arrah2e", "ARRAH2E"}, {"fujitsu_ardb1", "ARDB1"},
 {"fujitsu_arreb1e", "ARREB1E"}, {"tcl112", "TAC-09CHSD"},
 {"tcl_gz055", "GZ-055B-E1|SSA-09H"}, {"electrolux_tcl", "EACM CL/N3"},
 {"electrolux_electra", "YKR-H/531E"}, {"kelon168", "DG11R2-01"},
 {"whirlpool", "DG11J13A|DG11J1-04"}, {"whirlpool191", "DG11J191"},
};
const CatalogEntry *catalog(size_t *count) { *count = sizeof(entries)/sizeof(entries[0]); return entries; }
const CatalogEntry *findCatalog(const char *id) {
  for (const auto &entry: entries) if (!strcmp(entry.id,id)) return &entry;
  return nullptr;
}
const CatalogEntry *matchCatalog(int16_t protocol, int16_t model) {
  // The same protocol can be sold under several brands. Never infer Funiki from
  // COOLIX alone; its named entry is only chosen explicitly by the user.
  if (protocol==COOLIX) return findCatalog("coolix");
  const CatalogEntry *fallback = nullptr;
  for (const auto &entry: entries) if (entry.protocol == protocol) {
    if (entry.model == model) return &entry;
    if (!fallback) fallback = &entry;
  }
  return fallback;
}
static unsigned char normalized(unsigned char c) {return c=='_' ? ' ':tolower(c);}
static bool exactBrand(const char *selector,const char *begin,const char *end) {
  while(begin<end && *selector && normalized(*selector)==normalized(*begin)) {++selector;++begin;}
  return begin==end && !*selector;
}
static bool exactModel(const char *selector,const char *begin,const char *end) {
  size_t matched=0;
  for(;;) {
    while(*selector && !isalnum(static_cast<unsigned char>(*selector))) ++selector;
    while(begin<end && !isalnum(static_cast<unsigned char>(*begin))) ++begin;
    if(!*selector || begin==end) return !*selector && begin==end && matched>=3;
    if(normalized(*selector++)!=normalized(*begin++)) return false;
    ++matched;
  }
}
bool catalogSelectorMatches(const char *selector,const CatalogEntry &entry) {
  if(!selector || !*selector) return false;
  const bool brandOnly=!strncmp(selector,"brand:",6);
  if(brandOnly) selector+=6;
  else if(findCatalog(selector)) return !strcmp(entry.id,selector);
  for(const char *part=entry.brand;*part;) {
    const char *end=strchr(part,'/');if(!end) end=part+strlen(part);
    if(exactBrand(selector,part,end)) return true;
    part=*end ? end+1:end;
  }
  // Mitsubishi Electric and Mitsubishi Heavy are separate choices, but the
  // umbrella name can be used when the user only knows "Mitsubishi".
  if(!strncmp(entry.brand,"Mitsubishi ",11) && exactBrand(selector,entry.brand,entry.brand+10)) return true;
  if(brandOnly) return false;
  for(const auto &aliases:modelAliases) if(!strcmp(aliases.id,entry.id)) {
    for(const char *part=aliases.models;*part;) {
      const char *end=strchr(part,'|');if(!end) end=part+strlen(part);
      if(exactModel(selector,part,end)) return true;
      part=*end ? end+1:end;
    }
  }
  return false;
}
bool catalogHasSelector(const char *selector) {
  for(const auto &entry:entries) if(catalogSelectorMatches(selector,entry)) return true;
  return false;
}
bool catalogAcceptsProtocol(const char *selector,int16_t protocol) {
  if(!strcmp(selector,"auto")) return true;
  for(const auto &entry:entries) if(entry.protocol==protocol && catalogSelectorMatches(selector,entry)) return true;
  return false;
}
bool catalogModelIsExplicit(int16_t protocol,int16_t model) {
  if(model<0) return false;
  for(const auto &entry:entries) if(entry.protocol==protocol && entry.model==model) return true;
  return false;
}
void applyCatalogLimits(ProfileMeta &m) {
  m.minTemp=kAppMin;m.maxTemp=kAppMax;
  // Native COOL encoders clamp these variants at 18C. Restrict before sending,
  // so the app never claims it sent 17C when the encoder actually emits 18C.
  if(m.protocol==DAIKIN2 || m.protocol==DAIKIN152 || m.protocol==KELON) m.minTemp=18;
  if(m.protocol==WHIRLPOOL_AC && m.model!=DG11J191) m.minTemp=18;
}
}
