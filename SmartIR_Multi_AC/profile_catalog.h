#pragma once
#include "ac_types.h"
namespace smartir {
struct CatalogEntry {
  const char *id, *brand, *modelHint;
  int16_t protocol, model;
  uint8_t previousPower;
  const char *sourceFile;
};
const CatalogEntry *catalog(size_t *count);
const CatalogEntry *findCatalog(const char *id);
const CatalogEntry *matchCatalog(int16_t protocol, int16_t model);
bool catalogSelectorMatches(const char *selector,const CatalogEntry &entry);
bool catalogHasSelector(const char *selector);
bool catalogAcceptsProtocol(const char *selector,int16_t protocol);
void applyCatalogLimits(ProfileMeta &meta);
bool catalogModelIsExplicit(int16_t protocol,int16_t model);
}
