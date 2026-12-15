#ifndef FLIGHT_LOGIC_H
#define FLIGHT_LOGIC_H
// Pure helpers that work on snapshots. No network, no drawing.
#include "DataHub.h"

// Indices into snap.ac of the nearest aircraft that pass the filters (nearest first).
// Returns how many were written to out[] (at most maxOut).
int selectNearest(const AdsbSnapshot& snap, bool filterGround, bool filterGliders, int* out, int maxOut);

struct BoardEntry {
  String flight;
  int    alt  = 0;
  float  dist = 0;
};

struct AirportBoard {
  BoardEntry arr[5];
  BoardEntry dep[5];
  int arrCount = 0;
  int depCount = 0;
};

// Arrivals (descending) and departures (climbing) below 10,000 ft, lowest first.
AirportBoard buildAirportBoard(const AdsbSnapshot& snap);

// Index of the aircraft best suited to infer the local airport (lowest, below 5,000 ft), or -1.
int inferenceCandidate(const AdsbSnapshot& snap);

// Origin/destination code used on screen: IATA, else ICAO, else "".
String airportCode(const String& iata, const String& icao);

#endif // FLIGHT_LOGIC_H
