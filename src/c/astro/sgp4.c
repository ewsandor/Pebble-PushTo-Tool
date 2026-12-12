// SGP4 near-Earth propagator, after Vallado, Crawford, Hujsak, Kelso, "Revisiting
// Spacetrack Report #3", AIAA 2006-6753 (sgp4init and sgp4, WGS-72 constants,
// improved mode). Deep space (SDP4) is not implemented.
//
// Like the rest of astro/ it calls no libm function (astro_math.h): the fractional
// powers are a Newton cube root and integer products, trig is astro_sincos and
// angles are wrapped with astro_wrap.
#include "sgp4.h"

#if defined(ASTRO_SATELLITES)

// The propagator is called from the event loop; keep its frame out of line so it
// is not merged into a caller (cf. EPHEMERIS_NOINLINE in ephemeris.c).
#define SGP4_NOINLINE __attribute__((noinline))

// WGS-72 (Vallado getgravconst): mu = 398600.8 km^3/s^2, Re = 6378.135 km.
#define RADIUS_EARTH_KM 6378.135
#define XKE 0.0743669161331734132  // 60 / sqrt(Re^3 / mu), 1 / min
#define J2 0.001082616
#define J3 (-0.00000253881)
#define J4 (-0.00000165597)
#define J3OJ2 (J3 / J2)
#define VKM_PER_SEC (RADIUS_EARTH_KM * XKE / 60.0)
#define DEEP_SPACE_PERIOD_MIN 225.0

// x^(1/3) for finite x > 0: scale into [1, 8), Newton from 1.5, scale back.
// Replaces pow(x, 1/3); converges to full double precision in 7 steps.
static double prv_cbrt(double x) {
  int shift = 0;
  while (x >= 8.0) { x *= 0.125; shift++; }
  while (x < 1.0) { x *= 8.0; shift--; }
  double y = 1.5;
  for (int i = 0; i < 7; i++) y = (2.0 * y + x / (y * y)) / 3.0;
  while (shift > 0) { y *= 2.0; shift--; }
  while (shift < 0) { y *= 0.5; shift++; }
  return y;
}

SGP4_NOINLINE bool astro_sgp4_init(const AstroSatElements *el, AstroSgp4State *st) {
  if (!el || !st || !astro_isfinite(el->epoch_jd_utc) || !astro_isfinite(el->bstar) ||
      !astro_isfinite(el->inclination) || !astro_isfinite(el->raan) ||
      !astro_isfinite(el->eccentricity) || !astro_isfinite(el->arg_perigee) ||
      !astro_isfinite(el->mean_anomaly) ||
      !astro_isfinite(el->mean_motion) || el->eccentricity < 0 || el->eccentricity >= 1.0 ||
      el->mean_motion <= 0) {
    return false;
  }
  double ecco = el->eccentricity;
  double sinio, cosio;
  astro_sincos(el->inclination, &sinio, &cosio);

  // initl: Kozai to Brouwer mean motion.
  double cosio2 = cosio * cosio;
  double omeosq = 1.0 - ecco * ecco;
  double rteosq = astro_sqrt(omeosq);
  double c = prv_cbrt(XKE / el->mean_motion);
  double ak = c * c;
  double d1 = 0.75 * J2 * (3.0 * cosio2 - 1.0) / (rteosq * omeosq);
  double del = d1 / (ak * ak);
  double adel = ak * (1.0 - del * del - del * (1.0 / 3.0 + 134.0 * del * del / 81.0));
  del = d1 / (adel * adel);
  double no = el->mean_motion / (1.0 + del);
  if (!(no > 0) || ASTRO_TWO_PI / no >= DEEP_SPACE_PERIOD_MIN) return false;  // SDP4 not supported
  c = prv_cbrt(XKE / no);
  double ao = c * c;
  double po = ao * omeosq;
  double con42 = 1.0 - 5.0 * cosio2;
  double con41 = -con42 - cosio2 - cosio2;
  double posq = po * po;
  double rp = ao * (1.0 - ecco);

  st->simple = rp < 220.0 / RADIUS_EARTH_KM + 1.0;
  double sfour = 78.0 / RADIUS_EARTH_KM + 1.0;
  double qzms24 = (120.0 - 78.0) / RADIUS_EARTH_KM;
  qzms24 *= qzms24;
  qzms24 *= qzms24;
  double perige = (rp - 1.0) * RADIUS_EARTH_KM;
  if (perige < 156.0) {  // below 156 km, s and q0 - s are altered
    sfour = perige < 98.0 ? 20.0 : perige - 78.0;
    qzms24 = (120.0 - sfour) / RADIUS_EARTH_KM;
    qzms24 *= qzms24;
    qzms24 *= qzms24;
    sfour = sfour / RADIUS_EARTH_KM + 1.0;
  }
  double pinvsq = 1.0 / posq;
  double tsi = 1.0 / (ao - sfour);
  double eta = ao * ecco * tsi;
  double etasq = eta * eta;
  double eeta = ecco * eta;
  double psisq = astro_fabs(1.0 - etasq);
  double tsi2 = tsi * tsi;
  double coef = qzms24 * tsi2 * tsi2;
  double coef1 = coef / (psisq * psisq * psisq * astro_sqrt(psisq));  // psisq^3.5
  double cc2 = coef1 * no * (ao * (1.0 + 1.5 * etasq + eeta * (4.0 + etasq)) +
               0.375 * J2 * tsi / psisq * con41 * (8.0 + 3.0 * etasq * (8.0 + etasq)));
  double cc1 = el->bstar * cc2;
  double cc3 = 0.0;
  if (ecco > 1.0e-4) cc3 = -2.0 * coef * tsi * J3OJ2 * no * sinio / ecco;
  double x1mth2 = 1.0 - cosio2;
  double cc4 = 2.0 * no * coef1 * ao * omeosq *
    (eta * (2.0 + 0.5 * etasq) + ecco * (0.5 + 2.0 * etasq) -
     J2 * tsi / (ao * psisq) *
     (-3.0 * con41 * (1.0 - 2.0 * eeta + etasq * (1.5 - 0.5 * eeta)) +
      0.75 * x1mth2 * (2.0 * etasq - eeta * (1.0 + etasq)) *
      astro_cos(2.0 * el->arg_perigee)));
  double cc5 = 2.0 * coef1 * ao * omeosq * (1.0 + 2.75 * (etasq + eeta) + eeta * etasq);
  double cosio4 = cosio2 * cosio2;
  double temp1 = 1.5 * J2 * pinvsq * no;
  double temp2 = 0.5 * temp1 * J2 * pinvsq;
  double temp3 = -0.46875 * J4 * pinvsq * pinvsq * no;
  st->mdot = no + 0.5 * temp1 * rteosq * con41 +
             0.0625 * temp2 * rteosq * (13.0 - 78.0 * cosio2 + 137.0 * cosio4);
  st->argpdot = -0.5 * temp1 * con42 + 0.0625 * temp2 * (7.0 - 114.0 * cosio2 + 395.0 * cosio4) +
                temp3 * (3.0 - 36.0 * cosio2 + 49.0 * cosio4);
  double xhdot1 = -temp1 * cosio;
  st->nodedot = xhdot1 + (0.5 * temp2 * (4.0 - 19.0 * cosio2) +
                          2.0 * temp3 * (3.0 - 7.0 * cosio2)) * cosio;
  st->omgcof = el->bstar * cc3 * astro_cos(el->arg_perigee);
  st->xmcof = ecco > 1.0e-4 ? -(2.0 / 3.0) * coef * el->bstar / eeta : 0.0;
  st->nodecf = 3.5 * omeosq * xhdot1 * cc1;
  st->t2cof = 1.5 * cc1;
  st->xlcof = astro_fabs(cosio + 1.0) > 1.5e-12
                  ? -0.25 * J3OJ2 * sinio * (3.0 + 5.0 * cosio) / (1.0 + cosio)
                  : -0.25 * J3OJ2 * sinio * (3.0 + 5.0 * cosio) / 1.5e-12;
  st->aycof = -0.5 * J3OJ2 * sinio;
  double sinmao, cosmo;
  astro_sincos(el->mean_anomaly, &sinmao, &cosmo);
  double delmotemp = 1.0 + eta * cosmo;
  st->delmo = delmotemp * delmotemp * delmotemp;
  st->sinmao = sinmao;
  st->d2 = st->d3 = st->d4 = st->t3cof = st->t4cof = st->t5cof = 0.0;
  if (!st->simple) {
    double cc1sq = cc1 * cc1;
    st->d2 = 4.0 * ao * tsi * cc1sq;
    double temp = st->d2 * tsi * cc1 / 3.0;
    st->d3 = (17.0 * ao + sfour) * temp;
    st->d4 = 0.5 * temp * ao * tsi * (221.0 * ao + 31.0 * sfour) * cc1;
    st->t3cof = st->d2 + 2.0 * cc1sq;
    st->t4cof = 0.25 * (3.0 * st->d3 + cc1 * (12.0 * st->d2 + 10.0 * cc1sq));
    st->t5cof = 0.2 * (3.0 * st->d4 + 12.0 * cc1 * st->d3 + 6.0 * st->d2 * st->d2 +
                       15.0 * cc1sq * (2.0 * st->d2 + cc1sq));
  }
  st->ecco = ecco;
  st->no_unkozai = no;
  st->ao = ao;
  st->mo = el->mean_anomaly;
  st->argpo = el->arg_perigee;
  st->nodeo = el->raan;
  st->inclo = el->inclination;
  st->cosio = cosio;
  st->sinio = sinio;
  st->cc1 = cc1;
  st->bcc4 = el->bstar * cc4;
  st->bcc5 = el->bstar * cc5;
  st->eta = eta;
  return true;
}

// Secular and drag update to time t (sgp4, up to the long-period step). Out of line
// so its locals are not live in the Kepler solution.
static SGP4_NOINLINE int prv_secular(const AstroSgp4State *s, double t, double *am,
                                     double *nm, double *em, double *mm, double *argpm,
                                     double *nodem) {
  double xmdf = s->mo + s->mdot * t;
  double argpdf = s->argpo + s->argpdot * t;
  double nodedf = s->nodeo + s->nodedot * t;
  double t2 = t * t;
  double tempa = 1.0 - s->cc1 * t;
  double tempe = s->bcc4 * t;
  double templ = s->t2cof * t2;
  *mm = xmdf;
  *argpm = argpdf;
  *nodem = nodedf + s->nodecf * t2;
  if (!s->simple) {
    double delmtemp = 1.0 + s->eta * astro_cos(xmdf);
    double temp = s->omgcof * t + s->xmcof * (delmtemp * delmtemp * delmtemp - s->delmo);
    *mm = xmdf + temp;
    *argpm = argpdf - temp;
    double t3 = t2 * t, t4 = t3 * t;
    tempa = tempa - s->d2 * t2 - s->d3 * t3 - s->d4 * t4;
    tempe += s->bcc5 * (astro_sin(*mm) - s->sinmao);
    templ += s->t3cof * t3 + t4 * (s->t4cof + t * s->t5cof);
  }
  *nm = s->no_unkozai;
  if (*nm <= 0.0) return 2;
  *am = s->ao * tempa * tempa;
  *nm = XKE / (*am * astro_sqrt(*am));  // xke / am^1.5
  *em = s->ecco - tempe;
  if (*em >= 1.0 || *em < -0.001) return 1;
  if (*em < 1.0e-6) *em = 1.0e-6;
  *mm += s->no_unkozai * templ;
  return 0;
}

SGP4_NOINLINE int astro_sgp4_propagate(const AstroSgp4State *s, double minutes_since_epoch,
                                       double r_km[3], double v_km_s[3]) {
  double am, nm, em, mm, argpm, nodem;
  int error = prv_secular(s, minutes_since_epoch, &am, &nm, &em, &mm, &argpm, &nodem);
  if (error) return error;
  double xlm = mm + argpm + nodem;
  nodem = astro_wrap(nodem);
  argpm = astro_wrap(argpm);
  xlm = astro_wrap(xlm);
  mm = astro_wrap(xlm - argpm - nodem);
  if (em < 0.0 || em > 1.0) return 3;

  // Long-period periodics.
  double sinip = s->sinio, cosip = s->cosio;
  double sinarg, cosarg;
  astro_sincos(argpm, &sinarg, &cosarg);
  double axnl = em * cosarg;
  double temp = 1.0 / (am * (1.0 - em * em));
  double aynl = em * sinarg + temp * s->aycof;
  double xl = mm + argpm + nodem + temp * s->xlcof * axnl;

  // Kepler's equation (Newton, Vallado's damping).
  double u = astro_wrap(xl - nodem);
  double eo1 = u, tem5 = 9999.9, sineo1 = 0, coseo1 = 1;
  for (int ktr = 1; astro_fabs(tem5) >= 1.0e-12 && ktr <= 10; ktr++) {
    astro_sincos(eo1, &sineo1, &coseo1);
    tem5 = 1.0 - coseo1 * axnl - sineo1 * aynl;
    tem5 = (u - aynl * coseo1 + axnl * sineo1 - eo1) / tem5;
    if (astro_fabs(tem5) >= 0.95) tem5 = tem5 > 0.0 ? 0.95 : -0.95;
    eo1 += tem5;
  }

  // Short-period preliminary quantities.
  double ecose = axnl * coseo1 + aynl * sineo1;
  double esine = axnl * sineo1 - aynl * coseo1;
  double el2 = axnl * axnl + aynl * aynl;
  double pl = am * (1.0 - el2);
  if (pl < 0.0) return 4;
  double rl = am * (1.0 - ecose);
  double rdotl = astro_sqrt(am) * esine / rl;
  double rvdotl = astro_sqrt(pl) / rl;
  double betal = astro_sqrt(1.0 - el2);
  temp = esine / (1.0 + betal);
  double sinu = am / rl * (sineo1 - aynl - axnl * temp);
  double cosu = am / rl * (coseo1 - axnl + aynl * temp);
  double su = astro_atan2(sinu, cosu);
  double sin2u = (cosu + cosu) * sinu;
  double cos2u = 1.0 - 2.0 * sinu * sinu;
  temp = 1.0 / pl;
  double temp1 = 0.5 * J2 * temp;
  double temp2 = temp1 * temp;

  // Update for short-period periodics.
  double cosio2 = cosip * cosip;
  double con41 = 3.0 * cosio2 - 1.0;
  double x1mth2 = 1.0 - cosio2;
  double x7thm1 = 7.0 * cosio2 - 1.0;
  double mrt = rl * (1.0 - 1.5 * temp2 * betal * con41) + 0.5 * temp1 * x1mth2 * cos2u;
  su -= 0.25 * temp2 * x7thm1 * sin2u;
  double xnode = nodem + 1.5 * temp2 * cosip * sin2u;
  double xinc = s->inclo + 1.5 * temp2 * cosip * sinip * cos2u;
  double mvt = rdotl - nm * temp1 * x1mth2 * sin2u / XKE;
  double rvdot = rvdotl + nm * temp1 * (x1mth2 * cos2u + 1.5 * con41) / XKE;

  // Orientation vectors.
  double sinsu, cossu, snod, cnod, sini, cosi;
  astro_sincos(su, &sinsu, &cossu);
  astro_sincos(xnode, &snod, &cnod);
  astro_sincos(xinc, &sini, &cosi);
  double xmx = -snod * cosi, xmy = cnod * cosi;
  double ux = xmx * sinsu + cnod * cossu;
  double uy = xmy * sinsu + snod * cossu;
  double uz = sini * sinsu;
  double vx = xmx * cossu - cnod * sinsu;
  double vy = xmy * cossu - snod * sinsu;
  double vz = sini * cossu;
  double mr = mrt * RADIUS_EARTH_KM;
  r_km[0] = mr * ux;
  r_km[1] = mr * uy;
  r_km[2] = mr * uz;
  v_km_s[0] = (mvt * ux + rvdot * vx) * VKM_PER_SEC;
  v_km_s[1] = (mvt * uy + rvdot * vy) * VKM_PER_SEC;
  v_km_s[2] = (mvt * uz + rvdot * vz) * VKM_PER_SEC;
  return mrt < 1.0 ? 6 : 0;  // below the earth's surface: decayed
}

bool astro_satellite_equatorial(double jd_utc, const double r_teme_km[3],
                                AstroEquatorial *out) {
  if (!r_teme_km || !out || !astro_isfinite(jd_utc) || !astro_isfinite(r_teme_km[0]) ||
      !astro_isfinite(r_teme_km[1]) || !astro_isfinite(r_teme_km[2])) {
    return false;
  }
  double rxy = astro_sqrt(r_teme_km[0] * r_teme_km[0] + r_teme_km[1] * r_teme_km[1]);
  double range = astro_sqrt(rxy * rxy + r_teme_km[2] * r_teme_km[2]);
  if (!(range > 0)) return false;
  // Equation of the equinoxes as in astro_local_sidereal: GAST = GMST + dpsi cos(eps).
  double dpsi, deps, epsilon;
  astro_nutation(astro_julian_tt(jd_utc), &dpsi, &deps, &epsilon);
  out->ra = astro_wrap(astro_atan2(r_teme_km[1], r_teme_km[0]) + dpsi * astro_cos(epsilon + deps));
  out->dec = astro_atan2(r_teme_km[2], rxy);
  out->distance_au = range / ASTRO_AU_KM;
  return true;
}

#endif  // ASTRO_SATELLITES
