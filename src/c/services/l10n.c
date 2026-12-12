#include "l10n.h"

const char *l10n(StringId id) {
  static const char *const english[STR_COUNT] = {
    [STR_AZ] = "AZ",
    [STR_EL] = "EL",
    [STR_RISE] = "Rise",
    [STR_SET] = "Set",
    [STR_CIRCUMPOLAR] = "Circumpolar",
    [STR_NEVER_RISES] = "Never rises",
    [STR_NO_GPS] = "No GPS fix",
    [STR_LOCATION_DENIED] = "Location denied",
    [STR_CLOCK_UNSET] = "Clock not set",
    [STR_NO_MATCHES] = "No objects match filters",
    [STR_OBJECTS_FILTERED] = "Some catalog objects were filtered. Adjust filters in the Pebble app."
                             "\n\nScroll to continue.",
    [STR_FILTER_NEEDS_LOCATION] = "Elevation filter needs location",
    [STR_UPDATING_LOCATION] = "Updating location...",
    [STR_ALTITUDE_UNKNOWN] = "GPS altitude unknown: using sea level",
    [STR_FLASHLIGHT_ON] = "Flashlight on",
    [STR_FLASHLIGHT_OFF] = "Flashlight off",
    [STR_FLASHLIGHT_UNAVAILABLE] = "Flashlight unavailable",
    [STR_POSITION_UNAVAILABLE] = "Position unavailable",
    [STR_EVALUATION_FAILED] = "Unable to evaluate objects",
    [STR_CATALOG_UNAVAILABLE] = "Catalog unavailable",
    [STR_MAGNITUDE] = "Magnitude",
    [STR_MAG_SHORT] = "mag",
    [STR_LOADING] = "Loading",
    [STR_PHONE_NEEDED] = "Phone needed",
    [STR_OUT_OF_DATE] = "May be out of date",
    [STR_TOO_LARGE] = "Catalog too large",
    [STR_FAV_ADDED] = "Added to Favorites",
    [STR_FAV_REMOVED] = "Removed from Favorites",
    [STR_FAV_ADDED_SYNC] = "Added (will sync)",
    [STR_FAV_REMOVED_SYNC] = "Removed (will sync)",
    [STR_FAV_FULL] = "Favorites full",
    [STR_FAV_EMPTY] = "Long-press Up to add",
    [STR_TYPE_STAR] = "Star",
    [STR_TYPE_GALAXY] = "Galaxy",
    [STR_TYPE_OPEN_CLUSTER] = "Open cluster",
    [STR_TYPE_GLOBULAR_CLUSTER] = "Globular cluster",
    [STR_TYPE_NEBULA] = "Nebula",
    [STR_TYPE_PLANETARY_NEBULA] = "Planetary nebula",
    [STR_TYPE_CONSTELLATION] = "Constellation",
    [STR_TYPE_OTHER] = "Deep-sky object",
    [STR_TYPE_DOUBLE_STAR] = "Double star",
    [STR_TYPE_ASTERISM] = "Asterism",
    [STR_TYPE_PLANET] = "Planet",
    [STR_TYPE_DWARF_PLANET] = "Dwarf planet",
    [STR_TYPE_ASTEROID] = "Asteroid",
    [STR_TYPE_MOON] = "Moon",
    [STR_TYPE_VARIABLE_STAR] = "Variable star",
    [STR_TYPE_MULTIPLE_STAR] = "Multiple star",
  };
  return (unsigned)id < STR_COUNT ? english[id] : "";
}

const char *l10n_object_type(uint8_t type) {
  return type < L10N_OBJECT_TYPE_COUNT ? l10n((StringId)(STR_TYPE_STAR + type)) : "";
}
