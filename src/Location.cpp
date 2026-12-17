#include <Preferences.h>
#include <math.h>

#include "Config.h"
#include "Location.h"

namespace
{
LocationData location;
bool locationChanged = false;

bool coordinatesValid(double latitude, double longitude)
{
  return isfinite(latitude) && isfinite(longitude) &&
         latitude >= -90.0 && latitude <= 90.0 &&
         longitude >= -180.0 && longitude <= 180.0;
}

void copyName(char *destination, size_t size, const char *source)
{
  if (source == nullptr || source[0] == '\0')
  {
    snprintf(destination, size, "%s", "Lokasi");
    return;
  }

  snprintf(destination, size, "%s", source);
}

void loadDefaults()
{
  location.latitude = DEFAULT_LATITUDE;
  location.longitude = DEFAULT_LONGITUDE;
  snprintf(location.name, sizeof(location.name), "%s", DEFAULT_LOCATION_NAME);
}
} // namespace

void initLocation()
{
  loadDefaults();

  Preferences prefs;
  if (prefs.begin("location", true))
  {
    const double latitude = prefs.getDouble("lat", location.latitude);
    const double longitude = prefs.getDouble("lon", location.longitude);
    const String name = prefs.getString("name", "");
    prefs.end();

    if (coordinatesValid(latitude, longitude))
    {
      location.latitude = latitude;
      location.longitude = longitude;
    }

    if (name.length() > 0)
    {
      copyName(location.name, sizeof(location.name), name.c_str());
    }
  }

  locationChanged = false;
}

const LocationData &currentLocation()
{
  return location;
}

bool setLocation(double latitude, double longitude, const char *name)
{
  if (!coordinatesValid(latitude, longitude))
  {
    return false;
  }

  location.latitude = latitude;
  location.longitude = longitude;
  copyName(location.name, sizeof(location.name), name);

  Preferences prefs;
  if (prefs.begin("location", false))
  {
    prefs.putDouble("lat", location.latitude);
    prefs.putDouble("lon", location.longitude);
    prefs.putString("name", location.name);
    prefs.end();
  }

  locationChanged = true;

  Serial.printf(
      "Location updated: %.6f, %.6f (%s)\n",
      location.latitude,
      location.longitude,
      location.name);
  return true;
}

bool consumeLocationChanged()
{
  const bool changed = locationChanged;
  locationChanged = false;
  return changed;
}
