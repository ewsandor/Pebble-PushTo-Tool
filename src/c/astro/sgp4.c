// SGP4 / SDP4 propagator, after Vallado, Crawford, Hujsak, Kelso, "Revisiting
// Spacetrack Report #3", AIAA 2006-6753 (sgp4init, sgp4, and for deep space dscom, dpper,
// dsinit and dspace; WGS-72 constants, improved mode).
//
// Like the rest of astro/ it calls no libm function (astro_math.h): the fractional
// powers are a Newton cube root and integer products, trig is astro_sincos and
// angles are wrapped with astro_wrap.
//
// Deep space keeps its frames small on the 2 KB app stack: Vallado's dscom returns about 90
// values; here each pass of its sun/moon loop (prv_deep_body) writes that body's periodic
// coefficients and its share of dsinit's secular rates straight into the state (AstroSgp4Deep).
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
// Deep-space constants (Vallado's dscom, dpper, dsinit and dspace).
#define ZNS 1.19459e-5      // solar mean motion, rad / min
#define ZES 0.01675         // solar eccentricity
#define ZNL 1.5835218e-4    // lunar mean motion, rad / min
#define ZEL 0.05490         // lunar eccentricity
#define RPTIM 4.37526908801129966e-3  // earth rotation, rad / min (7.29211514668855e-5 rad/s)
#define DS_STEP_MIN 720.0
#define DS_MAX_SPAN_MIN 1.0e5  // longest deep-space propagation (error 7 beyond)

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

// fmod(x, 2 pi) with the sign of x, as Vallado's C++ code wraps the node (dpper's Lyddane branch
// mixes the node with other angles, so its representation must match, not only its value).
static double prv_fmod_2pi(double x) {
  double turns = x / ASTRO_TWO_PI;
  turns = turns >= 0 ? astro_floor(turns) : -astro_floor(-turns);
  return x - turns * ASTRO_TWO_PI;
}

// --- Deep space (SDP4): Vallado's dscom, dsinit, dpper and dspace. ---

// The orbit at the epoch as dscom sees it.
typedef struct {
  double em, emsq, rtemsq, sinim, cosim, sinomm, cosomm, xnoi;
  bool low_incl;  // inclination below 3 deg or above 177 deg: no node term (dsinit)
} Sgp4DeepOrbit;

// One pass of dscom's lsflg loop for the sun (body 0) or the moon (body 1), given the body's
// orbit orientation (zcosg .. zsinh) and constant cc: writes the dpper coefficients of that body
// and adds its secular rates (dsinit's ses .. shs, or sel .. shll) to the state. Vallado et al.,
// AIAA 2006-6753, dscom and dsinit.
static SGP4_NOINLINE void prv_deep_body(AstroSgp4Deep *ds, int body, const Sgp4DeepOrbit *o,
                                        const double g[6], double cc) {
  double zcosg = g[0], zsing = g[1], zcosi = g[2], zsini = g[3], zcosh = g[4], zsinh = g[5];
  double a1 = zcosg * zcosh + zsing * zcosi * zsinh;
  double a3 = -zsing * zcosh + zcosg * zcosi * zsinh;
  double a7 = -zcosg * zsinh + zsing * zcosi * zcosh;
  double a8 = zsing * zsini;
  double a9 = zsing * zsinh + zcosg * zcosi * zcosh;
  double a10 = zcosg * zsini;
  double a2 = o->cosim * a7 + o->sinim * a8;
  double a4 = o->cosim * a9 + o->sinim * a10;
  double a5 = -o->sinim * a7 + o->cosim * a8;
  double a6 = -o->sinim * a9 + o->cosim * a10;
  double x1 = a1 * o->cosomm + a2 * o->sinomm;
  double x2 = a3 * o->cosomm + a4 * o->sinomm;
  double x3 = -a1 * o->sinomm + a2 * o->cosomm;
  double x4 = -a3 * o->sinomm + a4 * o->cosomm;
  double x5 = a5 * o->sinomm, x6 = a6 * o->sinomm;
  double x7 = a5 * o->cosomm, x8 = a6 * o->cosomm;
  double emsq = o->emsq, betasq = 1.0 - emsq;
  double z31 = 12.0 * x1 * x1 - 3.0 * x3 * x3;
  double z32 = 24.0 * x1 * x2 - 6.0 * x3 * x4;
  double z33 = 12.0 * x2 * x2 - 3.0 * x4 * x4;
  double z1 = 3.0 * (a1 * a1 + a2 * a2) + z31 * emsq;
  double z2 = 6.0 * (a1 * a3 + a2 * a4) + z32 * emsq;
  double z3 = 3.0 * (a3 * a3 + a4 * a4) + z33 * emsq;
  double z11 = -6.0 * a1 * a5 + emsq * (-24.0 * x1 * x7 - 6.0 * x3 * x5);
  double z12 = -6.0 * (a1 * a6 + a3 * a5) +
               emsq * (-24.0 * (x2 * x7 + x1 * x8) - 6.0 * (x3 * x6 + x4 * x5));
  double z13 = -6.0 * a3 * a6 + emsq * (-24.0 * x2 * x8 - 6.0 * x4 * x6);
  double z21 = 6.0 * a2 * a5 + emsq * (24.0 * x1 * x5 - 6.0 * x3 * x7);
  double z22 = 6.0 * (a4 * a5 + a2 * a6) +
               emsq * (24.0 * (x2 * x5 + x1 * x6) - 6.0 * (x4 * x7 + x3 * x8));
  double z23 = 6.0 * a4 * a6 + emsq * (24.0 * x2 * x6 - 6.0 * x4 * x8);
  z1 = z1 + z1 + betasq * z31;
  z2 = z2 + z2 + betasq * z32;
  z3 = z3 + z3 + betasq * z33;
  double s3 = cc * o->xnoi;
  double s2 = -0.5 * s3 / o->rtemsq;
  double s4 = s3 * o->rtemsq;
  double s1 = -15.0 * o->em * s4;
  double s5 = x1 * x3 + x2 * x4;
  double s6 = x2 * x3 + x1 * x4;
  double s7 = x2 * x4 - x1 * x3;
  double ze = body ? ZEL : ZES, zn = body ? ZNL : ZNS;
  double *p = ds->per[body];  // e2 e3 i2 i3 l2 l3 l4 gh2 gh3 gh4 h2 h3
  p[0] = 2.0 * s1 * s6;
  p[1] = 2.0 * s1 * s7;
  p[2] = 2.0 * s2 * z12;
  p[3] = 2.0 * s2 * (z13 - z11);
  p[4] = -2.0 * s3 * z2;
  p[5] = -2.0 * s3 * (z3 - z1);
  p[6] = -2.0 * s3 * (-21.0 - 9.0 * emsq) * ze;
  p[7] = 2.0 * s4 * z32;
  p[8] = 2.0 * s4 * (z33 - z31);
  p[9] = -18.0 * s4 * ze;
  p[10] = -2.0 * s2 * z22;
  p[11] = -2.0 * s2 * (z23 - z21);
  // dsinit's secular rates of this body.
  double sh = o->low_incl ? 0.0 : -zn * s2 * (z21 + z23);
  if (o->sinim != 0.0) sh /= o->sinim;
  ds->dedt += s1 * zn * s5;
  ds->didt += s2 * zn * (z11 + z13);
  ds->dmdt -= zn * s3 * (z1 + z3 - 14.0 - 6.0 * emsq);
  ds->domdt += s4 * zn * (z31 + z33 - 6.0) - o->cosim * sh;
  ds->dnodt += sh;
}

// Greenwich mean sidereal angle (rad) of a UT1 Julian date: Vallado's gstime (IAU 1982).
static double prv_gstime(double jdut1) {
  double tut1 = (jdut1 - 2451545.0) / 36525.0;
  double seconds = -6.2e-6 * tut1 * tut1 * tut1 + 0.093104 * tut1 * tut1 +
                   (876600.0 * 3600.0 + 8640184.812866) * tut1 + 67310.54841;
  return astro_wrap(seconds * (ASTRO_PI / 180.0) / 240.0);
}

// dsinit's 12 h resonance coefficients (irez 2), in ds->res. Vallado et al., dsinit.
static SGP4_NOINLINE void prv_deep_half_day(AstroSgp4Deep *ds, double em, double sinim,
                                            double cosim, double nm, double aonv) {
  double emsq = em * em, eoc = em * emsq, cosisq = cosim * cosim;
  double g201 = -0.306 - (em - 0.64) * 0.440;
  double g211, g310, g322, g410, g422, g520, g521, g532, g533;
  if (em <= 0.65) {
    g211 = 3.616 - 13.2470 * em + 16.2900 * emsq;
    g310 = -19.302 + 117.3900 * em - 228.4190 * emsq + 156.5910 * eoc;
    g322 = -18.9068 + 109.7927 * em - 214.6334 * emsq + 146.5816 * eoc;
    g410 = -41.122 + 242.6940 * em - 471.0940 * emsq + 313.9530 * eoc;
    g422 = -146.407 + 841.8800 * em - 1629.014 * emsq + 1083.4350 * eoc;
    g520 = -532.114 + 3017.977 * em - 5740.032 * emsq + 3708.2760 * eoc;
  } else {
    g211 = -72.099 + 331.819 * em - 508.738 * emsq + 266.724 * eoc;
    g310 = -346.844 + 1582.851 * em - 2415.925 * emsq + 1246.113 * eoc;
    g322 = -342.585 + 1554.908 * em - 2366.899 * emsq + 1215.972 * eoc;
    g410 = -1052.797 + 4758.686 * em - 7193.992 * emsq + 3651.957 * eoc;
    g422 = -3581.690 + 16178.110 * em - 24462.770 * emsq + 12422.520 * eoc;
    g520 = em > 0.715 ? -5149.66 + 29936.92 * em - 54087.36 * emsq + 31324.56 * eoc
                      : 1464.74 - 4664.75 * em + 3763.64 * emsq;
  }
  if (em < 0.7) {
    g533 = -919.22770 + 4988.6100 * em - 9064.7700 * emsq + 5542.21 * eoc;
    g521 = -822.71072 + 4568.6173 * em - 8491.4146 * emsq + 5337.524 * eoc;
    g532 = -853.66600 + 4690.2500 * em - 8624.7700 * emsq + 5341.4 * eoc;
  } else {
    g533 = -37995.780 + 161616.52 * em - 229838.20 * emsq + 109377.94 * eoc;
    g521 = -51752.104 + 218913.95 * em - 309468.16 * emsq + 146349.42 * eoc;
    g532 = -40023.880 + 170470.89 * em - 242699.48 * emsq + 115605.82 * eoc;
  }
  double sini2 = sinim * sinim;
  double f220 = 0.75 * (1.0 + 2.0 * cosim + cosisq);
  double f221 = 1.5 * sini2;
  double f321 = 1.875 * sinim * (1.0 - 2.0 * cosim - 3.0 * cosisq);
  double f322 = -1.875 * sinim * (1.0 + 2.0 * cosim - 3.0 * cosisq);
  double f441 = 35.0 * sini2 * f220;
  double f442 = 39.3750 * sini2 * sini2;
  double f522 = 9.84375 * sinim * (sini2 * (1.0 - 2.0 * cosim - 5.0 * cosisq) +
                                   0.33333333 * (-2.0 + 4.0 * cosim + 6.0 * cosisq));
  double f523 = sinim * (4.92187512 * sini2 * (-2.0 - 4.0 * cosim + 10.0 * cosisq) +
                         6.56250012 * (1.0 + 2.0 * cosim - 3.0 * cosisq));
  double f542 = 29.53125 * sinim * (2.0 - 8.0 * cosim +
                                    cosisq * (-12.0 + 8.0 * cosim + 10.0 * cosisq));
  double f543 = 29.53125 * sinim * (-2.0 - 8.0 * cosim +
                                    cosisq * (12.0 + 8.0 * cosim - 10.0 * cosisq));
  double temp1 = 3.0 * nm * nm * aonv * aonv;
  double temp = temp1 * 1.7891679e-6;  // root22
  ds->res[0] = temp * f220 * g201;
  ds->res[1] = temp * f221 * g211;
  temp1 *= aonv;
  temp = temp1 * 3.7393792e-7;  // root32
  ds->res[2] = temp * f321 * g310;
  ds->res[3] = temp * f322 * g322;
  temp1 *= aonv;
  temp = 2.0 * temp1 * 7.3636953e-9;  // root44
  ds->res[4] = temp * f441 * g410;
  ds->res[5] = temp * f442 * g422;
  temp1 *= aonv;
  temp = temp1 * 1.1428639e-7;  // root52
  ds->res[6] = temp * f522 * g520;
  ds->res[7] = temp * f523 * g532;
  temp = 2.0 * temp1 * 2.1765803e-9;  // root54
  ds->res[8] = temp * f542 * g521;
  ds->res[9] = temp * f543 * g533;
}

// The deep-space part of sgp4init: dscom (lunar-solar terms at the epoch) and dsinit (secular
// rates and resonance). dpper at initialization changes nothing in the improved mode (its
// reference values peo .. pho are 0), so it is not called. Vallado et al., AIAA 2006-6753.
static SGP4_NOINLINE void prv_init_deep(const AstroSatElements *el, AstroSgp4State *st) {
  AstroSgp4Deep *ds = &st->ds;
  double epoch = el->epoch_jd_utc - 2433281.5;  // days since 1950 Jan 0.0
  Sgp4DeepOrbit o;
  double snodm, cnodm;
  astro_sincos(st->nodeo, &snodm, &cnodm);
  astro_sincos(st->argpo, &o.sinomm, &o.cosomm);
  o.sinim = st->sinio;
  o.cosim = st->cosio;
  o.em = st->ecco;
  o.emsq = o.em * o.em;
  o.rtemsq = astro_sqrt(1.0 - o.emsq);
  o.xnoi = 1.0 / st->no_unkozai;
  o.low_incl = st->inclo < 5.2359877e-2 || st->inclo > ASTRO_PI - 5.2359877e-2;

  // dscom: the lunar orbit at the epoch.
  double day = epoch + 18261.5;
  double xnodce = astro_wrap(4.5236020 - 9.2422029e-4 * day);
  double stem, ctem;
  astro_sincos(xnodce, &stem, &ctem);
  double zcosil = 0.91375164 - 0.03568096 * ctem;
  double zsinil = astro_sqrt(1.0 - zcosil * zcosil);
  double zsinhl = 0.089683511 * stem / zsinil;
  double zcoshl = astro_sqrt(1.0 - zsinhl * zsinhl);
  double gam = 5.8351514 + 0.0019443680 * day;
  double zx = astro_atan2(0.39785416 * stem / zsinil, zcoshl * ctem + 0.91744867 * zsinhl * stem);
  zx = gam + zx - xnodce;

  ds->dedt = ds->didt = ds->dmdt = ds->domdt = ds->dnodt = 0.0;
  double g[6] = {0.1945905, -0.98088458, 0.91744867, 0.39785416, cnodm, snodm};  // the sun
  prv_deep_body(ds, 0, &o, g, 2.9864797e-6);
  astro_sincos(zx, &g[1], &g[0]);  // the moon
  g[2] = zcosil;
  g[3] = zsinil;
  g[4] = zcoshl * cnodm + zsinhl * snodm;
  g[5] = snodm * zcoshl - cnodm * zsinhl;
  prv_deep_body(ds, 1, &o, g, 4.7968065e-7);
  ds->zmol = astro_wrap(4.7199672 + 0.22997150 * day - gam);
  ds->zmos = astro_wrap(6.2565837 + 0.017201977 * day);

  // dsinit: resonance.
  double nm = st->no_unkozai;
  ds->gsto = prv_gstime(el->epoch_jd_utc);
  ds->irez = 0;
  if (nm > 0.0034906585 && nm < 0.0052359877) ds->irez = 1;
  if (nm >= 8.26e-3 && nm <= 9.24e-3 && o.em >= 0.5) ds->irez = 2;
  ds->xfact = ds->xlamo = 0.0;
  if (ds->irez == 0) return;
  double c = prv_cbrt(nm / XKE);
  double aonv = c * c;
  double theta = ds->gsto;
  if (ds->irez == 2) {
    prv_deep_half_day(ds, o.em, o.sinim, o.cosim, nm, aonv);
    ds->xlamo = prv_fmod_2pi(st->mo + st->nodeo + st->nodeo - theta - theta);
    ds->xfact = st->mdot + ds->dmdt + 2.0 * (st->nodedot + ds->dnodt - RPTIM) - nm;
  } else {
    double emsq = o.emsq, sinim = o.sinim, cosim = o.cosim;
    double g200 = 1.0 + emsq * (-2.5 + 0.8125 * emsq);
    double g310 = 1.0 + 2.0 * emsq;
    double g300 = 1.0 + emsq * (-6.0 + 6.60937 * emsq);
    double f220 = 0.75 * (1.0 + cosim) * (1.0 + cosim);
    double f311 = 0.9375 * sinim * sinim * (1.0 + 3.0 * cosim) - 0.75 * (1.0 + cosim);
    double f330 = 1.0 + cosim;
    f330 = 1.875 * f330 * f330 * f330;
    double del1 = 3.0 * nm * nm * aonv * aonv;
    ds->res[1] = 2.0 * del1 * f220 * g200 * 1.7891679e-6;         // del2, q22
    ds->res[2] = 3.0 * del1 * f330 * g300 * 2.2123015e-7 * aonv;  // del3, q33
    ds->res[0] = del1 * f311 * g310 * 2.1460748e-6 * aonv;        // del1, q31
    ds->xlamo = prv_fmod_2pi(st->mo + st->nodeo + st->argpo - theta);
    ds->xfact = st->mdot + st->argpdot + st->nodedot - RPTIM + ds->dmdt + ds->domdt +
                ds->dnodt - nm;
  }
}

// The resonance derivatives at (xli, xni) and time atime: dspace's xndt, xldot, xnddt.
static void prv_deep_rates(const AstroSgp4State *s, double atime, double xli, double xni,
                           double out[3]) {
  const AstroSgp4Deep *ds = &s->ds;
  const double *d = ds->res;
  double xndt, xnddt;
  if (ds->irez != 2) {
    double s1, c1, s2, c2, s3, c3;
    astro_sincos(xli - 0.13130908, &s1, &c1);          // fasx2
    astro_sincos(2.0 * (xli - 2.8843198), &s2, &c2);   // fasx4
    astro_sincos(3.0 * (xli - 0.37448087), &s3, &c3);  // fasx6
    xndt = d[0] * s1 + d[1] * s2 + d[2] * s3;
    xnddt = d[0] * c1 + 2.0 * d[1] * c2 + 3.0 * d[2] * c3;
  } else {
    double xomi = s->argpo + s->argpdot * atime;
    double x2omi = xomi + xomi, x2li = xli + xli;
    // Arguments and coefficients of the ten terms; the last four count twice in xnddt.
    const double arg[10] = {x2omi + xli - 5.7686396, xli - 5.7686396,
                            xomi + xli - 0.95240898, -xomi + xli - 0.95240898,
                            xomi + xli - 1.0508330, -xomi + xli - 1.0508330,
                            x2omi + x2li - 1.8014998, x2li - 1.8014998,
                            xomi + x2li - 4.4108898, -xomi + x2li - 4.4108898};
    // d: 2201 2211 3210 3222 4410 4422 5220 5232 5421 5433; arg order above is
    // 2201 2211 3210 3222 5220 5232 4410 4422 5421 5433.
    static const unsigned char index[10] = {0, 1, 2, 3, 6, 7, 4, 5, 8, 9};
    xndt = xnddt = 0.0;
    for (int i = 0; i < 10; i++) {
      double sine, cosine;
      astro_sincos(arg[i], &sine, &cosine);
      double coef = d[index[i]];
      xndt += coef * sine;
      xnddt += (i >= 6 ? 2.0 : 1.0) * coef * cosine;
    }
  }
  out[0] = xndt;
  out[1] = xni + ds->xfact;  // xldot
  out[2] = xnddt * out[1];
}

// dspace: lunar-solar secular terms and the resonance integral (Euler-Maclaurin, 720 min
// steps) from the epoch to t. The integral restarts at the epoch on every call, so the state
// stays constant; Vallado's code caches it, which gives the same steps. Vallado et al., dspace.
static SGP4_NOINLINE void prv_dspace(const AstroSgp4State *s, double t, double *em,
                                     double *argpm, double *inclm, double *mm, double *nodem,
                                     double *nm) {
  const AstroSgp4Deep *ds = &s->ds;
  *em += ds->dedt * t;
  *inclm += ds->didt * t;
  *argpm += ds->domdt * t;
  *nodem += ds->dnodt * t;
  *mm += ds->dmdt * t;
  if (ds->irez == 0) return;
  double atime = 0.0, xni = s->no_unkozai, xli = ds->xlamo, ft = 0.0;
  double delt = t > 0.0 ? DS_STEP_MIN : -DS_STEP_MIN;
  double r[3];  // xndt, xldot, xnddt
  for (;;) {
    prv_deep_rates(s, atime, xli, xni, r);
    if (astro_fabs(t - atime) < DS_STEP_MIN) {
      ft = t - atime;
      break;
    }
    xli += r[1] * delt + r[0] * 259200.0;  // step2 = 720^2 / 2
    xni += r[0] * delt + r[2] * 259200.0;
    atime += delt;
  }
  *nm = xni + r[0] * ft + r[2] * ft * ft * 0.5;
  double xl = xli + r[1] * ft + r[0] * ft * ft * 0.5;
  double theta = astro_wrap(ds->gsto + t * RPTIM);
  *mm = ds->irez != 1 ? xl - 2.0 * *nodem + 2.0 * theta : xl - *nodem - *argpm + theta;
}

// dpper: lunar-solar periodics at time t, applied to the elements (improved mode, Lyddane
// modification below 0.2 rad of inclination). Vallado et al., dpper.
static SGP4_NOINLINE void prv_dpper(const AstroSgp4Deep *ds, double t, double *ep, double *inclp,
                                    double *nodep, double *argpp, double *mp) {
  double sum[5] = {0, 0, 0, 0, 0};  // e, i, l, gh, h
  for (int body = 0; body < 2; body++) {
    const double *p = ds->per[body];
    double zm = body ? ds->zmol + ZNL * t : ds->zmos + ZNS * t;
    double zf = zm + 2.0 * (body ? ZEL : ZES) * astro_sin(zm);
    double sinzf, coszf;
    astro_sincos(zf, &sinzf, &coszf);
    double f2 = 0.5 * sinzf * sinzf - 0.25;
    double f3 = -0.5 * sinzf * coszf;
    sum[0] += p[0] * f2 + p[1] * f3;
    sum[1] += p[2] * f2 + p[3] * f3;
    sum[2] += p[4] * f2 + p[5] * f3 + p[6] * sinzf;
    sum[3] += p[7] * f2 + p[8] * f3 + p[9] * sinzf;
    sum[4] += p[10] * f2 + p[11] * f3;
  }
  double pe = sum[0], pinc = sum[1], pl = sum[2], pgh = sum[3], ph = sum[4];
  *inclp += pinc;
  *ep += pe;
  double sinip, cosip;
  astro_sincos(*inclp, &sinip, &cosip);
  if (*inclp >= 0.2) {
    ph /= sinip;
    pgh -= cosip * ph;
    *argpp += pgh;
    *nodep += ph;
    *mp += pl;
  } else {
    double sinop, cosop;
    astro_sincos(*nodep, &sinop, &cosop);
    double alfdp = sinip * sinop + (ph * cosop + pinc * cosip * sinop);
    double betdp = sinip * cosop + (-ph * sinop + pinc * cosip * cosop);
    double node = prv_fmod_2pi(*nodep);
    double xls = *mp + *argpp + pl + pgh + (cosip - pinc * sinip) * node;
    double xnoh = node;
    node = astro_atan2(alfdp, betdp);
    if (astro_fabs(xnoh - node) > ASTRO_PI) node += node < xnoh ? ASTRO_TWO_PI : -ASTRO_TWO_PI;
    *mp += pl;
    *argpp = xls - *mp - cosip * node;
    *nodep = node;
  }
}

// Near-Earth part of sgp4init (initl and the drag and secular terms). Also computed for deep
// space, which is flagged here (st->deep) and finished by prv_init_deep. Out of line so this
// frame is gone before the deep-space helpers run.
static SGP4_NOINLINE bool prv_init_near(const AstroSatElements *el, AstroSgp4State *st) {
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
  if (!(no > 0)) return false;
  st->deep = ASTRO_TWO_PI / no >= DEEP_SPACE_PERIOD_MIN;
  c = prv_cbrt(XKE / no);
  double ao = c * c;
  double po = ao * omeosq;
  double con42 = 1.0 - 5.0 * cosio2;
  double con41 = -con42 - cosio2 - cosio2;
  double posq = po * po;
  double rp = ao * (1.0 - ecco);

  st->simple = st->deep || rp < 220.0 / RADIUS_EARTH_KM + 1.0;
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

SGP4_NOINLINE bool astro_sgp4_init(const AstroSatElements *el, AstroSgp4State *st) {
  if (!prv_init_near(el, st)) return false;
  if (st->deep) prv_init_deep(el, st);
  return true;
}

// Secular and drag update to time t (sgp4, up to the long-period step). Out of line
// so its locals are not live in the Kepler solution.
// The drag factors come back in drag[3] (tempa, tempe, templ); astro_sgp4_propagate applies them
// after the deep-space update, so prv_dspace never runs on top of this frame.
static SGP4_NOINLINE void prv_secular(const AstroSgp4State *s, double t, double drag[3],
                                      double *mm, double *argpm, double *nodem) {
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
  drag[0] = tempa;
  drag[1] = tempe;
  drag[2] = templ;
}

SGP4_NOINLINE int astro_sgp4_propagate(const AstroSgp4State *s, double minutes_since_epoch,
                                       double r_km[3], double v_km_s[3]) {
  double t = minutes_since_epoch;
  if (s->deep && astro_fabs(t) > DS_MAX_SPAN_MIN) return 7;
  double drag[3], mm, argpm, nodem;
  prv_secular(s, t, drag, &mm, &argpm, &nodem);
  double nm = s->no_unkozai, em = s->ecco, inclm = s->inclo, am;
  if (s->deep) prv_dspace(s, t, &em, &argpm, &inclm, &mm, &nodem, &nm);
  if (nm <= 0.0) return 2;
  if (s->deep) {
    double c = prv_cbrt(XKE / nm);
    am = c * c * drag[0] * drag[0];
  } else {
    am = s->ao * drag[0] * drag[0];
  }
  nm = XKE / (am * astro_sqrt(am));  // xke / am^1.5
  em -= drag[1];
  if (em >= 1.0 || em < -0.001) return 1;
  if (em < 1.0e-6) em = 1.0e-6;
  mm += s->no_unkozai * drag[2];
  double xlm = mm + argpm + nodem;
  nodem = prv_fmod_2pi(nodem);
  argpm = astro_wrap(argpm);
  xlm = astro_wrap(xlm);
  mm = astro_wrap(xlm - argpm - nodem);

  // Lunar-solar periodics (deep space).
  double sinip = s->sinio, cosip = s->cosio, aycof = s->aycof, xlcof = s->xlcof;
  if (s->deep) {
    prv_dpper(&s->ds, minutes_since_epoch, &em, &inclm, &nodem, &argpm, &mm);
    if (inclm < 0.0) {
      inclm = -inclm;
      nodem += ASTRO_PI;
      argpm -= ASTRO_PI;
    }
  }
  if (em < 0.0 || em > 1.0) return 3;
  if (s->deep) {
    astro_sincos(inclm, &sinip, &cosip);
    aycof = -0.5 * J3OJ2 * sinip;
    xlcof = -0.25 * J3OJ2 * sinip * (3.0 + 5.0 * cosip) /
            (astro_fabs(cosip + 1.0) > 1.5e-12 ? 1.0 + cosip : 1.5e-12);
  }

  // Long-period periodics.
  double sinarg, cosarg;
  astro_sincos(argpm, &sinarg, &cosarg);
  double axnl = em * cosarg;
  double temp = 1.0 / (am * (1.0 - em * em));
  double aynl = em * sinarg + temp * aycof;
  double xl = mm + argpm + nodem + temp * xlcof * axnl;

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
  double xinc = inclm + 1.5 * temp2 * cosip * sinip * cos2u;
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

bool astro_sat_is_geosynchronous(const AstroSatElements *elements) {
  double rev_per_day = elements->mean_motion * 1440.0 / ASTRO_TWO_PI;
  return rev_per_day >= 0.9 && rev_per_day <= 1.1 && elements->eccentricity < 0.1;
}

#endif  // ASTRO_SATELLITES
