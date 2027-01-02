#pragma once
// Writes small BGL files byte by byte. Layout from the public descriptions of the FSX file format:
// little endian, every record starts with u16 id and u32 size (size includes these six bytes)
#include <QByteArray>
#include <QList>
#include <QString>
#include <cmath>
#include <cstring>

struct Bytes
{
  QByteArray d;
  template<typename T> Bytes& raw(T v) { d.append(reinterpret_cast<const char *>(&v), sizeof(T)); return *this; }
  Bytes& u8(int v) { return raw(quint8(v)); }
  Bytes& u16(int v) { return raw(quint16(v)); }
  Bytes& u32(quint32 v) { return raw(v); }
  Bytes& i32(qint32 v) { return raw(v); }
  Bytes& u64(quint64 v) { return raw(v); }
  Bytes& f(double v) { return raw(float(v)); }
  Bytes& zero(int n) { d.append(n, '\0'); return *this; }
  Bytes& b(const QByteArray& a) { d.append(a); return *this; }
  /* Fixed length text filled with zeros */
  Bytes& txt(const QByteArray& a, int len) { d.append(a.left(len)); d.append(len - std::min(len, int(a.size())), '\0'); return *this; }
  /* 0x30000000 units are 360 degrees starting at 180 W. 0x20000000 units are 180 degrees starting at the north pole */
  Bytes& lon(double v) { return u32(quint32(std::llround((v + 180.) * 0x30000000 / 360.))); }
  Bytes& lat(double v) { return u32(quint32(std::llround((90. - v) * 0x20000000 / 180.))); }
  Bytes& pos(double x, double y) { return lon(x).lat(y); }
  Bytes& pos(double x, double y, double altMeter) { return lon(x).lat(y).i32(qint32(std::llround(altMeter * 1000.))); }
};

/* ICAO ident: base 38. Blank = 0, digits 2-11, letters 12-37 */
inline quint64 icaoNum(const char *s)
{
  quint64 v = 0;
  for(; *s; s++)
    v = v * 38 + (*s >= '0' && *s <= '9' ? *s - '0' + 2 : *s - 'A' + 12);
  return v;
}
inline quint32 icao(const char *s) { return quint32(icaoNum(s) << 5); }
/* Region in the lower 11 bits, airport ident above */
inline quint32 regAp(const char *region, const char *airport = "") { return quint32(icaoNum(airport) << 11 | icaoNum(region)); }
/* Fix of a procedure: type in the lower bits */
inline quint32 fix(int type, const char *s) { return quint32(icaoNum(s) << 5 | type); }

inline QByteArray mk(int id, const QByteArray& body)
{
  return Bytes().u16(id).u32(quint32(body.size() + 6)).b(body).d;
}
inline QByteArray mk(int id, const Bytes& body) { return mk(id, body.d); }
inline QByteArray nameRec(const QByteArray& name) { return mk(0x19, Bytes().b(name).zero(1)); }

struct BglSection { quint32 type; QList<QByteArray> records; };

/* One subsection for each section */
inline QByteArray bglFile(const QList<BglSection>& sections)
{
  int n = int(sections.size());
  Bytes h;
  // FILETIME of 2020-01-01T00:00:00Z
  quint64 ft = 132223104000000000ULL;
  h.u32(0x19920201).u32(0x38).u32(quint32(ft)).u32(quint32(ft >> 32)).u32(0x08051803).u32(quint32(n)).zero(32);
  quint32 subOffset = 0x38 + 20 * n, dataOffset = subOffset + 16 * n;
  Bytes sec, sub, data;
  for(const BglSection& s : sections)
  {
    quint32 size = 0;
    for(const QByteArray& r : s.records)
      size += quint32(r.size());
    sec.u32(s.type).u32(1).u32(1).u32(subOffset).u32(16);
    sub.u32(0).u32(quint32(s.records.size())).u32(dataOffset).u32(size);
    subOffset += 16;
    dataOffset += size;
    for(const QByteArray& r : s.records)
      data.b(r);
  }
  return h.d + sec.d + sub.d + data.d;
}

struct ApHead
{
  const char *ident = "";
  double x = 0, y = 0, altM = 0, tx = 0, ty = 0, talt = 0;
  float magvar = 0;
  quint32 fuel = 0;
  bool msfs = false;
  int msfsFlags = 0;
  int runways = 1;
};

inline QByteArray airport(const ApHead& a, const QByteArray& subs)
{
  Bytes b;
  b.u8(a.runways).u8(0).u8(0).u8(0).u8(0).u8(0);
  b.pos(a.x, a.y, a.altM).pos(a.tx, a.ty, a.talt).f(a.magvar).u32(icao(a.ident)).u32(0).u32(a.fuel);
  if(a.msfs)
    b.zero(2).u8(a.msfsFlags).zero(1).zero(12);
  else
    b.zero(4);
  return mk(0x3c, b.d + subs);
}

struct Rw
{
  double x = 0, y = 0, altM = 0, lenM = 0, widthM = 0, hdg = 0;
  int surface = 4, num1 = 0, des1 = 0, num2 = 0, des2 = 0;
  quint32 ils1 = 0, ils2 = 0;
  int markings = 0, lights = 0, pattern = 0;
  double patternAltM = 300;
};
inline QByteArray runway(const Rw& r, const QByteArray& subs = QByteArray())
{
  Bytes b;
  b.u16(r.surface).u8(r.num1).u8(r.des1).u8(r.num2).u8(r.des2).u32(r.ils1).u32(r.ils2);
  b.pos(r.x, r.y, r.altM).f(r.lenM).f(r.widthM).f(r.hdg).f(r.patternAltM).u16(r.markings).u8(r.lights).u8(r.pattern);
  return mk(0x04, b.d + subs);
}
inline QByteArray rwExt(int id, int surface, double len, double width) { return mk(id, Bytes().u16(surface).f(len).f(width)); }

struct Leg
{
  int type = 0x0f, alt = 0, flags = 0;
  quint32 fixv = 0, fixReg = 0, rec = 0, recReg = 0;
  double theta = 0, rho = 0, course = 0, dist = 0, alt1 = 0, alt2 = 0;
  double speed = 0, vert = 0;
  quint32 center = 0, centerReg = 0;
};
/* variant 0 = FSX, 1 = MSFS, 2 = MSFS 1.16, 3 = MSFS 1.18 */
inline QByteArray legs(int id, const QList<Leg>& list, int variant = 0)
{
  Bytes b;
  b.u16(int(list.size()));
  for(const Leg& l : list)
  {
    b.u8(l.type).u8(l.alt).u16(l.flags).u32(l.fixv).u32(l.fixReg).u32(l.rec).u32(l.recReg);
    b.f(l.theta).f(l.rho).f(l.course).f(l.dist).f(l.alt1).f(l.alt2);
    if(variant >= 1)
      b.f(l.speed).f(l.vert).zero(8);
    if(variant >= 2)
      b.u32(l.center).u32(l.centerReg);
    if(variant >= 3)
      b.zero(4);
  }
  return mk(id, b);
}
