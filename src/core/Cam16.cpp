#include "core/Cam16.h"

#include <algorithm>
#include <array>
#include <cmath>

// A port of what ColorStateList.modulateColor reads of Cam.java, CamUtils.java, Frame.java and
// HctSolver.java (frameworks/base core/java/com/android/internal/graphics/cam,
// android17-qpr2-release). Each step has the type it has there, float or double, as what a float
// drops can move a channel of the color by one; CMakeLists.txt keeps the compiler from fusing a
// product and a sum, which would drop less. Java's Math works in double alone, so a float goes to
// std::pow and the like as one. That is not enough on 32-bit x86 where the compiler computes on the
// x87, which keeps more bits between the steps: a few colors are off by one in a channel there.

namespace hydroid::res::detail {
namespace {

using Vec3 = std::array<double, 3>;
using Matrix = std::array<Vec3, 3>;

constexpr double kPi = 3.14159265358979323846;
constexpr float kPiF = static_cast<float>(kPi);

float powF(double base, double exponent) { return static_cast<float>(std::pow(base, exponent)); }

// CamUtils.

constexpr float kXyzToCam16Rgb[3][3] = {{0.401288f, 0.650173f, -0.051461f},
                                        {-0.250268f, 1.204414f, 0.045854f},
                                        {-0.002079f, 0.048952f, 0.953127f}};
constexpr float kWhitePointD65[3] = {95.047f, 100.0f, 108.883f};
constexpr Matrix kSrgbToXyz = {{{0.41233895, 0.35762064, 0.18051042},
                                {0.2126, 0.7152, 0.0722},
                                {0.01932141, 0.11916382, 0.95034478}}};
constexpr Matrix kXyzToSrgb = {{{3.2413774792388685, -1.5376652402851851, -0.49885366846268053},
                                {-0.9691452513005321, 1.8758853451067872, 0.04156585616912061},
                                {0.05562093689691305, -0.20395524564742123, 1.0571799111220335}}};

double signum(double x) { return x < 0 ? -1 : x == 0 ? 0 : 1; }

double product(const Vec3& row, const Vec3& v) {
  return row[0] * v[0] + row[1] * v[1] + row[2] * v[2];
}

// trueDelinearized: of a component of linear RGB, from 0 to 100, that of sRGB, from 0 to 255.
double toSrgb(double component) {
  const double normalized = component / 100.0;
  const double out = normalized <= 0.0031308 ? normalized * 12.92
                                             : 1.055 * std::pow(normalized, 1.0 / 2.4) - 0.055;
  return out * 255.0;
}

uint32_t delinearized(double component) {
  const double rounded = std::floor(toSrgb(component) + 0.5);
  if (!(rounded > 0)) return 0;  // what is no number too
  return static_cast<uint32_t>(std::min(rounded, 255.0));
}

uint32_t argbFromLinrgb(const Vec3& rgb) {
  return 0xff000000u | delinearized(rgb[0]) << 16 | delinearized(rgb[1]) << 8 |
         delinearized(rgb[2]);
}

// argbFromLstar: the gray.
uint32_t gray(double lStar) {
  const double f = (lStar + 16.0) / 116.0;
  constexpr double kKappa = 24389.0 / 27.0;
  constexpr double kEpsilon = 216.0 / 24389.0;
  const double cube = f * f * f;
  const double y = lStar > 8.0 ? cube : lStar / kKappa;
  const double xz = cube > kEpsilon ? cube : lStar / kKappa;
  const Vec3 xyz = {xz * kWhitePointD65[0], y * kWhitePointD65[1], xz * kWhitePointD65[2]};
  return argbFromLinrgb(
      {product(kXyzToSrgb[0], xyz), product(kXyzToSrgb[1], xyz), product(kXyzToSrgb[2], xyz)});
}

double yFromLStar(double lStar) {
  return lStar > 8.0 ? std::pow((lStar + 16.0) / 116.0, 3.0) * 100.0
                     : lStar / (24389.0 / 27.0) * 100.0;
}

float linearized(uint32_t component) {
  const float normalized = static_cast<float>(component) / 255.0f;
  if (normalized <= 0.04045f) return (normalized / 12.92f) * 100.0f;
  return powF((normalized + 0.055f) / 1.055f, 2.4f) * 100.0f;
}

// Frame: the conditions a color is seen in, of sRGB, Frame.DEFAULT.
struct Frame {
  float n;
  float aw;
  float nbb;
  float ncb;
  float c;
  float nc;
  float rgbD[3];
  float fl;
  float z;
};

Frame makeFrame() {
  const auto adaptingLuminance = static_cast<float>(200.0f / kPi * yFromLStar(50.0f) / 100.f);
  constexpr float kBackgroundLStar = 50.0f;
  constexpr float kSurround = 2.0f;
  float rgbW[3];
  for (int i = 0; i < 3; i++) {
    const float* row = kXyzToCam16Rgb[i];
    rgbW[i] =
        (kWhitePointD65[0] * row[0]) + (kWhitePointD65[1] * row[1]) + (kWhitePointD65[2] * row[2]);
  }
  Frame out;
  const float f = 0.8f + (kSurround / 10.0f);
  out.c = 0.59f + (0.69f - 0.59f) * ((f - 0.9f) * 10.0f);
  float d = f * (1.0f - ((1.0f / 3.6f) * static_cast<float>(std::exp(static_cast<double>(
                                             (-adaptingLuminance - 42.0f) / 92.0f)))));
  d = std::clamp(d, 0.0f, 1.0f);
  out.nc = f;
  for (int i = 0; i < 3; i++) out.rgbD[i] = d * (100.0f / rgbW[i]) + 1.0f - d;
  const float k = 1.0f / (5.0f * adaptingLuminance + 1.0f);
  const float k4 = k * k * k * k;
  const float k4F = 1.0f - k4;
  out.fl = (k4 * adaptingLuminance) +
           (0.1f * k4F * k4F * static_cast<float>(std::cbrt(5.0 * adaptingLuminance)));
  out.n = static_cast<float>(yFromLStar(kBackgroundLStar)) / kWhitePointD65[1];
  out.z = 1.48f + static_cast<float>(std::sqrt(static_cast<double>(out.n)));
  out.nbb = 0.725f / powF(out.n, 0.2);
  out.ncb = out.nbb;
  float rgbA[3];
  for (int i = 0; i < 3; i++) {
    const float factor = powF(out.fl * out.rgbD[i] * rgbW[i] / 100.0, 0.42);
    rgbA[i] = (400.0f * factor) / (factor + 27.13f);
  }
  out.aw = ((2.0f * rgbA[0]) + rgbA[1] + (0.05f * rgbA[2])) * out.nbb;
  return out;
}

const Frame& frame() {
  static const Frame kFrame = makeFrame();
  return kFrame;
}

// Cam.fromInt, but for what is not read of it.
struct Cam {
  float hue;
  float chroma;
};

Cam camOf(uint32_t argb) {
  const Frame& view = frame();
  const float r = linearized(argb >> 16 & 0xff);
  const float g = linearized(argb >> 8 & 0xff);
  const float b = linearized(argb & 0xff);
  float xyz[3];
  for (size_t i = 0; i < 3; i++) xyz[i] = static_cast<float>(product(kSrgbToXyz[i], {r, g, b}));
  // To the responses of the cones, less the illuminant, adapted to it.
  float adapted[3];
  for (int i = 0; i < 3; i++) {
    const float* row = kXyzToCam16Rgb[i];
    const float cone = (xyz[0] * row[0]) + (xyz[1] * row[1]) + (xyz[2] * row[2]);
    const float discounted = view.rgbD[i] * cone;
    const float factor = powF(view.fl * std::fabs(discounted) / 100.0, 0.42);
    adapted[i] = static_cast<float>(signum(discounted)) * 400.0f * factor / (factor + 27.13f);
  }
  const float rA = adapted[0];
  const float gA = adapted[1];
  const float bA = adapted[2];
  const float redGreen = static_cast<float>(11.0 * rA + -12.0 * gA + bA) / 11.0f;
  const float yellowBlue = static_cast<float>(rA + gA - 2.0 * bA) / 9.0f;
  const float u = (20.0f * rA + 20.0f * gA + 21.0f * bA) / 20.0f;
  const float p2 = (40.0f * rA + 20.0f * gA + bA) / 20.0f;
  const auto radians = static_cast<float>(
      std::atan2(static_cast<double>(yellowBlue), static_cast<double>(redGreen)));
  const float degrees = radians * 180.0f / kPiF;
  const float hue = degrees < 0 ? degrees + 360.0f : degrees >= 360 ? degrees - 360.0f : degrees;
  const float ac = p2 * view.nbb;
  const float j = 100.0f * powF(ac / view.aw, view.c * view.z);
  const float huePrime = hue < 20.14 ? hue + 360 : hue;
  const float eHue = 0.25f * static_cast<float>(std::cos(huePrime * kPi / 180.0 + 2.0) + 3.8);
  const float p1 = 50000.0f / 13.0f * eHue * view.nc * view.ncb;
  const float t = p1 *
                  static_cast<float>(std::sqrt(
                      static_cast<double>(redGreen * redGreen + yellowBlue * yellowBlue))) /
                  (u + 0.305f);
  const float alpha = powF(t, 0.9) * powF(1.64 - std::pow(0.29, static_cast<double>(view.n)), 0.73);
  return {hue, alpha * static_cast<float>(std::sqrt(j / 100.0))};
}

// HctSolver.

constexpr Matrix kScaledDiscountFromLinrgb = {
    {{0.001200833568784504, 0.002389694492170889, 0.0002795742885861124},
     {0.0005891086651375999, 0.0029785502573438758, 0.0003270666104008398},
     {0.00010146692491640572, 0.0005364214359186694, 0.0032979401770712076}}};
constexpr Matrix kLinrgbFromScaledDiscount = {
    {{1373.2198709594231, -1100.4251190754821, -7.278681089101213},
     {-271.815969077903, 559.6580465940733, -32.46047482791194},
     {1.9622899599665666, -57.173814538844006, 308.7233197812385}}};
constexpr Vec3 kYFromLinrgb = {0.2126, 0.7152, 0.0722};

// Where the planes between two values of an 8-bit channel cross its axis of linear RGB.
constexpr double kCriticalPlanes[255] = {
    0.015176349177441876, 0.045529047532325624, 0.07588174588720938, 0.10623444424209313,
    0.13658714259697685,  0.16693984095186062,  0.19729253930674434, 0.2276452376616281,
    0.2579979360165119,   0.28835063437139563,  0.3188300904430532,  0.350925934958123,
    0.3848314933096426,   0.42057480301049466,  0.458183274052838,   0.4976837250274023,
    0.5391024159806381,   0.5824650784040898,   0.6277969426914107,  0.6751227633498623,
    0.7244668422128921,   0.775853049866786,    0.829304845476233,   0.8848452951698498,
    0.942497089126609,    1.0022825574869039,   1.0642236851973577,  1.1283421258858297,
    1.1946592148522128,   1.2631959812511864,   1.3339731595349034,  1.407011200216447,
    1.4823302800086415,   1.5599503113873272,   1.6398909516233677,  1.7221716113234105,
    1.8068114625156377,   1.8938294463134073,   1.9832442801866852,  2.075074464868551,
    2.1693382909216234,   2.2660538449872063,   2.36523901573795,    2.4669114995532007,
    2.5710888059345764,   2.6777882626779785,   2.7870270208169257,  2.898822059350997,
    3.0131901897720907,   3.1301480604002863,   3.2497121605402226,  3.3718988244681087,
    3.4967242352587946,   3.624204428461639,    3.754355295633311,   3.887192587735158,
    4.022731918402185,    4.160988767090289,    4.301978482107941,   4.445716283538092,
    4.592217266055746,    4.741496401646282,    4.893568542229298,   5.048448422192488,
    5.20615066083972,     5.3666897647573375,   5.5300801301023865,  5.696336044816294,
    5.865471690767354,    6.037501145825082,    6.212438385869475,   6.390297286737924,
    6.571091626112461,    6.7548350853498045,   6.941541251256611,   7.131223617812143,
    7.323895587840543,    7.5195704746346665,   7.7182615035334345,  7.919981813454504,
    8.124744458384042,    8.332562408825165,    8.543448553206703,   8.757415699253682,
    8.974476575321063,    9.194643831691977,    9.417930041841839,   9.644347703669503,
    9.873909240696694,    10.106627003236781,   10.342513269534024,  10.58158024687427,
    10.8238400726681,     11.069304815507364,   11.317986476196008,  11.569896988756009,
    11.825048221409341,   12.083451977536606,   12.345119996613247,  12.610063955123938,
    12.878295467455942,   13.149826086772048,   13.42466730586372,   13.702830557985108,
    13.984327217668513,   14.269168601521828,   14.55736596900856,   14.848930523210871,
    15.143873411576273,   15.44220572664832,    15.743938506781891,  16.04908273684337,
    16.35764934889634,    16.66964922287304,    16.985093187232053,  17.30399201960269,
    17.62635644741625,    17.95219714852476,    18.281524751807332,  18.614349837764564,
    18.95068293910138,    19.290534541298456,   19.633915083172692,  19.98083495742689,
    20.331304511189067,   20.685334046541502,   21.042933821039977,  21.404114048223256,
    21.76888489811322,    22.137256497705877,   22.50923893145328,   22.884842241736916,
    23.264076429332462,   23.6469514538663,     24.033477234264016,  24.42366364919083,
    24.817520537484558,   25.21505769858089,    25.61628489293138,   26.021211842414342,
    26.429848230738664,   26.842203703840827,   27.258287870275353,  27.678110301598522,
    28.10168053274597,    28.529008062403893,   28.96010235337422,   29.39497283293396,
    29.83362889318845,    30.276079891419332,   30.722335150426627,  31.172403958865512,
    31.62629557157785,    32.08401920991837,    32.54558406207592,   33.010999283389665,
    33.4802739966603,     33.953417292456834,   34.430438229418264,  34.911345834551085,
    35.39614910352207,    35.88485700094671,    36.37747846067349,   36.87402238606382,
    37.37449765026789,    37.87891309649659,    38.38727753828926,   38.89959975977785,
    39.41588851594697,    39.93615253289054,    40.460400508064545,  40.98864111053629,
    41.520882981230194,   42.05713473317016,    42.597404951718396,  43.141702194811224,
    43.6900349931913,     44.24241185063697,    44.798841244188324,  45.35933162437017,
    45.92389141541209,    46.49252901546552,    47.065252796817916,  47.64207110610409,
    48.22299226451468,    48.808024568002054,   49.3971762874833,    49.9904556690408,
    50.587870934119984,   51.189430279724725,   51.79514187861014,   52.40501387947288,
    53.0190544071392,     53.637271562750364,   54.259673423945976,  54.88626804504493,
    55.517063457223934,   56.15206766869424,    56.79128866487574,   57.43473440856916,
    58.08241284012621,    58.734331877617365,   59.39049941699807,   60.05092333227251,
    60.715611475655585,   61.38457167773311,    62.057811747619894,  62.7353394731159,
    63.417162620860914,   64.10328893648692,    64.79372614476921,   65.48848194977529,
    66.18756403501224,    66.89098006357258,    67.59873767827808,   68.31084450182222,
    69.02730813691093,    69.74813616640164,    70.47333615344107,   71.20291564160104,
    71.93688215501312,    72.67524319850172,    73.41800625771542,   74.16517879925733,
    74.9167682708136,     75.67278210128072,    76.43322770089146,   77.1981124613393,
    77.96744375590167,    78.74122893956174,    79.51947534912904,   80.30219030335869,
    81.08938110306934,    81.88105503125999,    82.67721935322541,   83.4778813166706,
    84.28304815182372,    85.09272707154808,    85.90692527145302,   86.72564993000343,
    87.54890820862819,    88.3767072518277,     89.2090541872801,    90.04595612594655,
    90.88742016217518,    91.73345337380438,    92.58406282226491,   93.43925555268066,
    94.29903859396902,    95.16341895893969,    96.03240364439274,   96.9059996312159,
    97.78421388448044,    98.6670533535366,     99.55452497210776,
};

double sanitizeRadians(double angle) { return std::fmod(angle + kPi * 8, kPi * 2); }

double hueOf(const Vec3& linrgb) {
  Vec3 adapted;
  for (size_t i = 0; i < 3; i++) {
    const double component = product(kScaledDiscountFromLinrgb[i], linrgb);
    const double factor = std::pow(std::fabs(component), 0.42);
    adapted[i] = signum(component) * 400.0 * factor / (factor + 27.13);
  }
  const double a = (11.0 * adapted[0] + -12.0 * adapted[1] + adapted[2]) / 11.0;
  const double b = (adapted[0] + adapted[1] - 2.0 * adapted[2]) / 9.0;
  return std::atan2(b, a);
}

bool areInCyclicOrder(double a, double b, double c) {
  return sanitizeRadians(b - a) < sanitizeRadians(c - a);
}

// setCoordinate: where the line from `source` to `target` has `coordinate` on `axis`.
Vec3 pointAt(const Vec3& source, double coordinate, const Vec3& target, size_t axis) {
  const double from = source[axis];
  const double to = target[axis];
  const double t = to == from ? to : (coordinate - from) / (to - from);
  return {source[0] + (target[0] - source[0]) * t, source[1] + (target[1] - source[1]) * t,
          source[2] + (target[2] - source[2]) * t};
}

// The vertex `n`, of 12, of where the plane of the luminance `y` meets the cube of RGB, whose first
// is -1 if there is none.
Vec3 nthVertex(double y, int n) {
  const double kR = kYFromLinrgb[0];
  const double kG = kYFromLinrgb[1];
  const double kB = kYFromLinrgb[2];
  const double coordA = n % 4 <= 1 ? 0.0 : 100.0;
  const double coordB = n % 2 == 0 ? 0.0 : 100.0;
  const auto isBounded = [](double x) { return 0.0 <= x && x <= 100.0; };
  constexpr Vec3 kNone = {-1.0, -1.0, -1.0};
  if (n < 4) {
    const double r = (y - coordA * kG - coordB * kB) / kR;
    return isBounded(r) ? Vec3{r, coordA, coordB} : kNone;
  }
  if (n < 8) {
    const double g = (y - coordB * kR - coordA * kB) / kG;
    return isBounded(g) ? Vec3{coordB, g, coordA} : kNone;
  }
  const double b = (y - coordA * kR - coordB * kG) / kB;
  return isBounded(b) ? Vec3{coordA, coordB, b} : kNone;
}

// The two of those vertices that `targetHue` is between.
std::array<Vec3, 2> bisectToSegment(double y, double targetHue) {
  Vec3 left = {-1.0, -1.0, -1.0};
  Vec3 right = left;
  double leftHue = 0.0;
  double rightHue = 0.0;
  bool initialized = false;
  bool uncut = true;
  for (int n = 0; n < 12; n++) {
    const Vec3 mid = nthVertex(y, n);
    if (mid[0] < 0) continue;
    const double midHue = hueOf(mid);
    if (!initialized) {
      left = mid;
      right = mid;
      leftHue = midHue;
      rightHue = midHue;
      initialized = true;
      continue;
    }
    if (uncut || areInCyclicOrder(leftHue, midHue, rightHue)) {
      uncut = false;
      if (areInCyclicOrder(leftHue, targetHue, midHue)) {
        right = mid;
        rightHue = midHue;
      } else {
        left = mid;
        leftHue = midHue;
      }
    }
  }
  return {left, right};
}

int criticalPlaneBelow(double x) { return static_cast<int>(std::floor(x - 0.5)); }
int criticalPlaneAbove(double x) { return static_cast<int>(std::ceil(x - 0.5)); }

// The color of the luminance `y` and the hue at the edge of the cube.
uint32_t bisectToLimit(double y, double targetHue) {
  auto [left, right] = bisectToSegment(y, targetHue);
  double leftHue = hueOf(left);
  for (size_t axis = 0; axis < 3; axis++) {
    if (left[axis] == right[axis]) continue;
    int lPlane;
    int rPlane;
    if (left[axis] < right[axis]) {
      lPlane = criticalPlaneBelow(toSrgb(left[axis]));
      rPlane = criticalPlaneAbove(toSrgb(right[axis]));
    } else {
      lPlane = criticalPlaneAbove(toSrgb(left[axis]));
      rPlane = criticalPlaneBelow(toSrgb(right[axis]));
    }
    for (int i = 0; i < 8 && std::abs(rPlane - lPlane) > 1; i++) {
      const int mPlane = static_cast<int>(std::floor((lPlane + rPlane) / 2.0));
      const Vec3 mid = pointAt(left, kCriticalPlanes[mPlane], right, axis);
      const double midHue = hueOf(mid);
      if (areInCyclicOrder(leftHue, targetHue, midHue)) {
        right = mid;
        rPlane = mPlane;
      } else {
        left = mid;
        leftHue = midHue;
        lPlane = mPlane;
      }
    }
  }
  return argbFromLinrgb(
      {(left[0] + right[0]) / 2, (left[1] + right[1]) / 2, (left[2] + right[2]) / 2});
}

double inverseChromaticAdaptation(double adapted) {
  const double magnitude = std::fabs(adapted);
  const double base = std::max(27.13 * magnitude / (400.0 - magnitude), 0.0);
  return signum(adapted) * std::pow(base, 1.0 / 0.42);
}

// The color of the luminance `y`, hue and chroma, or 0 if sRGB has none.
uint32_t findResultByJ(double hueRadians, double chroma, double y) {
  const Frame& view = frame();
  double j = std::sqrt(y) * 11.0;
  const double tInnerCoeff = 1 / std::pow(1.64 - std::pow(0.29, static_cast<double>(view.n)), 0.73);
  const double eHue = 0.25 * (std::cos(hueRadians + 2.0) + 3.8);
  const double p1 = eHue * (50000.0 / 13.0) * view.nc * view.ncb;
  const double hSin = std::sin(hueRadians);
  const double hCos = std::cos(hueRadians);
  for (int round = 0; round < 5; round++) {
    const double jNormalized = j / 100.0;
    const double alpha = chroma == 0.0 || j == 0.0 ? 0.0 : chroma / std::sqrt(jNormalized);
    const double t = std::pow(alpha * tInnerCoeff, 1.0 / 0.9);
    const double ac = view.aw * std::pow(jNormalized, 1.0 / view.c / view.z);
    const double p2 = ac / view.nbb;
    const double gamma = 23.0 * (p2 + 0.305) * t / (23.0 * p1 + 11 * t * hCos + 108.0 * t * hSin);
    const double a = gamma * hCos;
    const double b = gamma * hSin;
    const Vec3 scaled = {
        inverseChromaticAdaptation((460.0 * p2 + 451.0 * a + 288.0 * b) / 1403.0),
        inverseChromaticAdaptation((460.0 * p2 - 891.0 * a - 261.0 * b) / 1403.0),
        inverseChromaticAdaptation((460.0 * p2 - 220.0 * a - 6300.0 * b) / 1403.0)};
    const Vec3 linrgb = {product(kLinrgbFromScaledDiscount[0], scaled),
                         product(kLinrgbFromScaledDiscount[1], scaled),
                         product(kLinrgbFromScaledDiscount[2], scaled)};
    if (linrgb[0] < 0 || linrgb[1] < 0 || linrgb[2] < 0) return 0;
    const double fnj = product(kYFromLinrgb, linrgb);
    if (fnj <= 0) return 0;
    if (round == 4 || std::fabs(fnj - y) < 0.002) {
      if (linrgb[0] > 100.01 || linrgb[1] > 100.01 || linrgb[2] > 100.01) return 0;
      return argbFromLinrgb(linrgb);
    }
    j = j - (fnj - y) * j / (2 * fnj);
  }
  return 0;
}

uint32_t solve(double hueDegrees, double chroma, double lStar) {
  if (chroma < 0.0001 || lStar < 0.0001 || lStar > 99.9999) return gray(lStar);
  hueDegrees = std::fmod(hueDegrees, 360.0);
  if (hueDegrees < 0) hueDegrees = hueDegrees + 360.0;
  const double hueRadians = hueDegrees * (kPi / 180.0);
  const double y = yFromLStar(lStar);
  const uint32_t exact = findResultByJ(hueRadians, chroma, y);
  return exact != 0 ? exact : bisectToLimit(y, hueRadians);
}

}  // namespace

uint32_t withLStar(uint32_t argb, float lStar) {
  const Cam cam = camOf(argb);
  return solve(cam.hue, cam.chroma, lStar);
}

}  // namespace hydroid::res::detail
