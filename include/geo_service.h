#pragma once

#include <Arduino.h>
#include "config.h"

namespace GeoService {

// Looks up an address, city, ZIP, or airport via OpenStreetMap Nominatim.
// Automatically pauses Core 0 ADS-B fetching while executing TLS so heap never collides.
bool geocodeAddress(const char* query, double& outLat, double& outLon,
                    String& outName, String& outError);

// Finds up to MAX_AIRPORTS nearest airports around (homeLat, homeLon) using 3-tier failover:
//   1. overpass-api.de  ->  2. overpass.kumi.systems  ->  3. nominatim.openstreetmap.org
// Populates `outAirportsStr` in "CODE:lat,lon;..." format and returns JSON array in `outJson` if non-null.
bool findNearestAirports(double homeLat, double homeLon,
                         char* outAirportsStr, size_t outStrSize,
                         String& outSummary, String& outSource, String& outError,
                         String* outJsonArray = nullptr);

// Fetches live airport full name + weather (METAR) for any 4-char ICAO airport via NOAA AviationWeather.
bool fetchAirportInfo(const char* icaoCode, String& outName, MetarInfo& outMetar);

// Fetches up to MAX_CITIES nearby cities/towns for background radar orientation overlay.
bool findNearbyCities(double homeLat, double homeLon,
                      char* outCitiesStr, size_t outStrSize,
                      String& outSummary, String& outError);

} // namespace GeoService
