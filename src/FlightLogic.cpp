#include "FlightLogic.h"

int selectNearest(const AdsbSnapshot& snap, bool filterGround, bool filterGliders, int* out, int maxOut) {
  int n = 0;
  for (size_t i = 0; i < snap.ac.size() && n < maxOut; i++) {
    const Aircraft& a = snap.ac[i];
    if (filterGround && a.alt <= 0) continue;
    // NOTE: ADS-B category B1 is the glider code; A4/C0 look like a long-standing bug.
    // Behaviour kept as-is on purpose, decide separately whether to change it.
    if (filterGliders && (a.cat == "A4" || a.cat == "C0")) continue;
    out[n++] = (int)i;
  }
  return n;
}

static void insertSorted(BoardEntry* list, int& count, const BoardEntry& e) {
  int pos = count;
  for (int i = 0; i < count; i++) if (e.alt < list[i].alt) { pos = i; break; }
  if (pos >= 5) return;
  int last = (count < 5) ? count : 4;
  for (int j = last; j > pos; j--) list[j] = list[j - 1];
  list[pos] = e;
  if (count < 5) count++;
}

AirportBoard buildAirportBoard(const AdsbSnapshot& snap) {
  AirportBoard b;
  for (const Aircraft& a : snap.ac) {
    if (a.alt <= 0 || a.alt >= 10000) continue;
    BoardEntry e; e.flight = a.flight; e.alt = a.alt; e.dist = a.dist;
    if (a.vspd < -200)     insertSorted(b.arr, b.arrCount, e);
    else if (a.vspd > 200) insertSorted(b.dep, b.depCount, e);
  }
  return b;
}

int inferenceCandidate(const AdsbSnapshot& snap) {
  int best = -1;
  int bestAlt = 99999;
  for (size_t i = 0; i < snap.ac.size(); i++) {
    const Aircraft& a = snap.ac[i];
    if (a.alt <= 0 || a.alt >= 5000 || a.lat == 0) continue;
    if (a.flight.length() <= 2 || a.flight == "???") continue;
    if (a.alt < bestAlt) { bestAlt = a.alt; best = (int)i; }
  }
  return best;
}

String airportCode(const String& iata, const String& icao) {
  return iata.length() ? iata : icao;
}
