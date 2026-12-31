// Sky test: shader skies. Included by gl_skydome.cpp.
// dz_sky      0 the map's own picture, 1 smooth, 2 painted, 3 the map's picture with time of day, 4 sun as a separate object
// dz_skytime  hour of the day to start from; dz_skyspeed  game hours per real second; dz_skyclouds  0..1
#include <math.h>
#include "w_wad.h"

CVAR(Int, dz_sky, 0, 0)
CVAR(Float, dz_skytime, 10.f, 0)
CVAR(Float, dz_skyspeed, 0.f, 0)
CVAR(Float, dz_skyclouds, 0.45f, 0)
EXTERN_CVAR(Int, dz_rain)
CVAR(Float, dz_skywind, 4.f, 0)        // how fast the clouds drift; 0 = still
CVAR(Int, dz_skyhour, 10, 0)          // the whole hour now
CVAR(Int, dz_skytics, 2000, 0)       // the same in the map's day cycle (12000 a day, 0 = 06:00), for clock.acs
bool sky_in_room;                     // drawing over the map's own sky room: its arrows, stars and moon are kept
extern long gl_frameMS;

static const char *skyVertex =
"varying vec3 ray;\n"
"void main() { ray = gl_Vertex.xyz; gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; }";

static const char *skyFragment =
"varying vec3 ray;\n"                                          // x, up, map y
"uniform float timer, drift, clouds, style, fade, room; uniform vec3 sundir;\n"
"float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
"float noise(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
"  return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y); }\n"
"float fbm(vec2 p) { float v = 0.0, a = 0.5; for (int i = 0; i < 5; i++) { v += a * noise(p); p = p * 2.03 + vec2(17.1, 9.2); a *= 0.5; } return v; }\n"
"void main() {\n"
"  vec3 d = normalize(ray); float up = max(d.y, 0.0), s = sundir.y;\n"
"  float keep = mix(1.0, smoothstep(-0.225, -0.205, d.y), room);\n"   // below the room's horizon: its pictures, arrows and all
"  float day = smoothstep(-0.12, 0.28, s), night = 1.0 - smoothstep(-0.18, 0.06, s);\n"
"  float dusk = 1.0 - smoothstep(0.0, 0.42, abs(s - 0.04));\n"
"  float toward = max(dot(normalize(d.xz + 0.0001), normalize(sundir.xz + 0.0001)), 0.0);\n"
"  vec3 sky = mix(mix(vec3(0.035, 0.055, 0.11), vec3(0.008, 0.012, 0.035), pow(up, 0.5)),\n"
"                 mix(vec3(0.70, 0.79, 0.88), vec3(0.20, 0.39, 0.70), pow(up, 0.6)), day);\n"
"  vec3 warm = mix(vec3(1.0, 0.52, 0.22), vec3(0.30, 0.27, 0.50), smoothstep(0.0, 0.45, up));\n"
"  sky = mix(sky, warm, dusk * (0.3 + 0.7 * toward * toward) * (1.0 - smoothstep(0.25, 0.8, up)));\n"
"  if (style > 1.5 && style < 2.5) sky = floor(sky * 11.0 + 0.5) / 11.0;\n"     // painted: flat bands
   // clouds on a flat layer high above, drifting
"  vec2 p = d.xz / (up + 0.13) * 1.5 + vec2(drift * 0.012, drift * 0.004);\n"
"  float n = fbm(p + 0.6 * fbm(p * 1.7 - drift * 0.01));\n"
"  float edge = 0.78 - clouds * 0.62;\n"
"  float cover = smoothstep(edge - 0.02, edge + 0.22, n) * smoothstep(0.0, 0.10, d.y);\n"
"  float thick = smoothstep(edge + 0.08, edge + 0.34, n);\n"
"  vec3 lit = mix(vec3(0.09, 0.11, 0.17), vec3(0.97, 0.97, 0.98), day);\n"
"  vec3 dark = mix(vec3(0.05, 0.06, 0.10), vec3(0.56, 0.61, 0.70), day);\n"
"  lit = mix(lit, vec3(1.0, 0.66, 0.42), dusk * 0.75); dark = mix(dark, vec3(0.42, 0.28, 0.40), dusk * 0.7);\n"
"  float storm = smoothstep(0.7, 1.0, clouds);\n"
"  lit = mix(lit, lit * vec3(0.55, 0.58, 0.62), storm); dark = mix(dark, dark * vec3(0.55, 0.57, 0.6), storm);\n"
"  vec3 cloudcolour = mix(lit, dark, thick);\n"
"  if (style > 1.5 && style < 2.5) {\n"                          // painted: two flat tones and an inked rim
"    float line = step(edge + 0.04, n) - step(edge + 0.065, n);\n"
"    cloudcolour = mix(lit, dark, step(edge + 0.19, n)) * (1.0 - 0.6 * line);\n"
"    cover = step(edge + 0.04, n) * step(0.04, d.y);\n"
"  }\n"
"  float sun = dot(d, sundir), moon = dot(d, -sundir);\n"
"  float disc = smoothstep(0.99915, 0.99935, sun);\n"
"  vec3 suncolour = mix(vec3(1.0, 0.45, 0.18), vec3(1.0, 0.97, 0.86), smoothstep(0.02, 0.35, s));\n"
"  vec3 glow = suncolour * (pow(max(sun, 0.0), 350.0) * 0.55 + pow(max(sun, 0.0), 12.0) * 0.22) * smoothstep(-0.1, 0.05, s);\n"
"  float moondisc = smoothstep(0.99935, 0.9995, moon) * night * (1.0 - room);\n"
"  vec3 mooncolour = vec3(0.86, 0.89, 0.95) * (0.75 + 0.3 * noise(d.xy * 140.0));\n"
"  vec2 cell = floor(vec2(atan(d.z, d.x) * 260.0, d.y * 260.0));\n"
"  float star = step(0.9965, hash(cell)) * night * smoothstep(0.03, 0.2, d.y) * (0.6 + 0.4 * sin(timer * 3.0 + hash(cell + 5.0) * 40.0)) * (1.0 - room);\n"
"  vec3 behind = glow + mooncolour * moondisc + vec3(star) * (1.0 - moondisc);\n"
"  if (style < 3.5 || style > 4.5) behind += suncolour * disc * 1.5 * step(-0.02, d.y);\n"
"  if (style > 30.5 && style < 31.5) {\n"                        // 3, first pass: tint the picture (multiplied)
"    vec3 tint = mix(vec3(0.10, 0.13, 0.24), vec3(1.0), day);\n"
"    tint = mix(tint, vec3(1.0, 0.66, 0.46), dusk * (0.5 + 0.5 * toward));\n"
"    gl_FragColor = vec4(mix(vec3(1.0), tint * (1.0 - 0.35 * storm), fade * keep), 1.0); return; }\n"
"  if (style > 32.5) {\n"                                        // night: dim cloud over the room's own night sky
"    float rim = pow(max(moon, 0.0), 6.0);\n"
"    vec3 c = mix(vec3(0.085, 0.095, 0.125), vec3(0.030, 0.035, 0.052), thick) + vec3(0.09, 0.10, 0.13) * rim * (1.0 - thick);\n"
"    float a = cover * (0.75 + 0.2 * thick);\n"
"    gl_FragColor = vec4(c * a, a) * fade * keep; return; }\n"
"  if (style > 31.5) {\n"                                        // 3, second pass: moving clouds, sun, moon, stars over it
"    float a = cover * smoothstep(0.02, 0.3, d.y);\n"
"    vec3 add = vec3(star) * (1.0 - a);\n"
"    gl_FragColor = vec4(cloudcolour * a + add, a) * fade * keep; return; }\n"
"  vec3 colour = mix(sky + behind * (1.0 - 0.8 * storm), cloudcolour, cover * 0.96);\n"
"  if (style > 3.5) {\n"                                         // 4: the sun is its own object, in front of the clouds
"    vec3 across = normalize(cross(sundir, vec3(0.0, 0.0, 1.0))), upward = cross(across, sundir);\n"
"    vec2 q = vec2(dot(d, across), dot(d, upward)) / 0.045;\n"
"    float r = length(q), a = atan(q.y, q.x), spikes = 1.0 + 0.45 * step(0.0, sin(a * 11.0));\n"
"    if (sun > 0.9 && d.y > 0.0 && r < spikes) colour = r < 0.82 ? vec3(1.0, 0.93, 0.55) : vec3(0.93, 0.55, 0.12);\n"
"  }\n"
"  gl_FragColor = vec4(colour, fade * keep);\n"
"}\n";

static GLuint skyProgram;
static bool skyTried;
static GLint skyTimer, skyClouds, skyStyle, skySun, skyFade, skyDrift, skyRoom;

bool SkyShader()
{
	if (!skyTried)
	{
		skyTried = true;
		GLuint program = glCreateProgram();
		const char *source[2] = { skyVertex, skyFragment };
		for (int i = 0; i < 2; i++)
		{
			GLuint shader = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
			glShaderSource(shader, 1, &source[i], NULL);
			glCompileShader(shader);
			glAttachShader(program, shader);
			glDeleteShader(shader);          // goes when the program does
		}
		glLinkProgram(program);
		GLint linked = 0;
		glGetObjectParameteriv(program, GL_LINK_STATUS, &linked);
		if (!linked)
		{
			char log[4000] = "";
			glGetProgramInfoLog(program, sizeof(log), NULL, log);
			Printf("Sky shader did not link: %s\n", log);
		}
		else
		{
			skyProgram = program;
			skyTimer = glGetUniformLocation(program, "timer");
			skyDrift = glGetUniformLocation(program, "drift");
			skyClouds = glGetUniformLocation(program, "clouds");
			skyStyle = glGetUniformLocation(program, "style");
			skySun = glGetUniformLocation(program, "sundir");
			skyFade = glGetUniformLocation(program, "fade");
			skyRoom = glGetUniformLocation(program, "room");
			Printf("Sky shader ready\n");
		}
	}
	return skyProgram != 0;
}

// called when the renderer is torn down (a video mode change deletes the OpenGL context)
void SkyRelease()
{
	if (skyProgram) glDeleteProgram(skyProgram);
	skyProgram = 0;
	skyTried = false;
}

// Shared weather (Weather01): the server's script sends these to every player through ACS globals 59..62.
// Between messages the clock and the clouds carry on at the pace of the last two.
struct SharedWeather { bool on; float hour, cloud, rain, wet, drift; };
static SharedWeather wx;

static float HourGap(float to, float from) { float d = fmodf(to - from + 36.f, 24.f) - 12.f; return d; }

// Only the DoomZ weather script turns this on: its library has to be among the loaded files, so another
// mod that happens to use the same globals has no effect.
static bool WeatherLoaded()
{
	static int loaded = -1;
	if (loaded < 0) loaded = Wads.CheckNumForName("ZFWTHR", ns_acslibrary) >= 0;
	return loaded != 0;
}

static void WeatherUpdate()
{
	if (!WeatherLoaded()) return;
	static int seq = 0, seqtime = 0;
	static unsigned synced = 0, last = 0;
	static float hourT, driftT, hourRate, driftRate, cloudT, rainT, wetT, hourSent, driftSent;
	const unsigned now = gl_frameMS;
	const float dt = (last && now > last) ? MIN<unsigned>(now - last, 200u) / 1000.f : 0.f;
	last = now;
	if (ACS_GlobalVars[59] != seq)
	{
		seq = ACS_GlobalVars[59];
		const float h = fmodf(ACS_GlobalVars[60] / 500.f + 6.f, 24.f), d = ACS_GlobalVars[62] / 100.f;
		const int pack = ACS_GlobalVars[61];
		const float apart = (now - synced) / 1000.f;
		const bool fresh = !wx.on;
		if (!fresh && apart > .2f && apart < 3.f) { hourRate = HourGap(h, hourSent) / apart; driftRate = (d - driftSent) / apart; }
		else hourRate = driftRate = 0.f;
		hourT = hourSent = h; driftT = driftSent = d;     // rates compare what was sent, not my guess since
		cloudT = MIN((pack & 255) / 100.f, 1.f); rainT = MIN(((pack >> 8) & 255) / 100.f, 1.f); wetT = MIN(((pack >> 16) & 255) / 100.f, 1.f);
		synced = now; seqtime = level.time;
		if (fresh) { wx.hour = h; wx.drift = d; wx.cloud = cloudT; wx.rain = rainT; wx.wet = wetT; }
	}
	wx.on = seq != 0 && level.time >= seqtime && level.time - seqtime < 175;
	if (!wx.on) return;
	if (now - synced > 2500) hourRate = driftRate = 0.f;          // paused, or the server has gone quiet
	const float near1 = MIN(1.f, dt * 2.f);
	hourT = fmodf(hourT + hourRate * dt + 24.f, 24.f);
	driftT += driftRate * dt;
	const float gap = HourGap(hourT, wx.hour);
	wx.hour = fabsf(gap) > .5f ? hourT : fmodf(wx.hour + hourRate * dt + gap * near1 + 24.f, 24.f);
	wx.drift = fabsf(driftT - wx.drift) > 20.f ? driftT : wx.drift + driftRate * dt + (driftT - wx.drift) * near1;
	wx.cloud += (cloudT - wx.cloud) * near1;
	wx.rain += (rainT - wx.rain) * near1;
	wx.wet += (wetT - wx.wet) * near1;
}

bool WeatherOn() { return wx.on; }
float WeatherRain() { return wx.rain; }
float WeatherWet() { return wx.wet; }

float SkyHour()
{
	WeatherUpdate();
	if (wx.on)
	{
		dz_skyhour = int(wx.hour);
		return wx.hour;
	}
	static float hour = -1, asked = -1;
	static unsigned last = 0;
	const unsigned now = gl_frameMS;
	if (asked != *dz_skytime) hour = asked = dz_skytime;
	if (last && now > last && now - last < 500) hour = fmodf(hour + (now - last) * 0.001f * dz_skyspeed, 24.f);
	last = now;
	dz_skyhour = int(hour);
	dz_skytics = (int((hour - 6.f) * 500.f) % 12000 + 12000) % 12000;
	return hour;
}

// Nothing here may change the game: SkyOrbsRestore() puts every actor back once the sky room is drawn.
struct SkyOrbSaved { AActor *orb; fixed_t x, z, prevx, prevz, alpha; };
static SkyOrbSaved skySaved[4];
static int skySavedCount;

void SkyOrbsRestore()
{
	while (skySavedCount > 0)
	{
		const SkyOrbSaved &s = skySaved[--skySavedCount];
		s.orb->x = s.x; s.orb->z = s.z; s.orb->PrevX = s.prevx; s.orb->PrevZ = s.prevz; s.orb->alpha = s.alpha;
	}
}

// The map script moves the sky room's sun (tids 8100, 8101) and moon (8102, 8103) at its own pace, and my clock
// can only set it to whole hours. Place them here from the clock each frame so they glide. Picture only.
void SkyOrbs()
{
	if (!dz_sky && !wx.on) return;        // the DoomZ sky is off: leave the map as it is
	SkyOrbsRestore();
	const float a = (SkyHour() - 6.f) / 12.f * 3.14159265f;
	const bool night = sinf(a) < 0;
	for (int i = 0; i < 4; i++)
	{
		FActorIterator it(8100 + i);
		AActor *orb = it.Next();
		if (orb == NULL) continue;
		const SkyOrbSaved saved = { orb, orb->x, orb->z, orb->PrevX, orb->PrevZ, orb->alpha };
		skySaved[skySavedCount++] = saved;
		const float dir = i < 2 ? 1.f : -1.f;
		orb->x = orb->PrevX = FLOAT2FIXED(30000.f + dir * 205.f * cosf(a));
		orb->z = orb->PrevZ = FLOAT2FIXED(246.f + dir * 186.f * sinf(a));
		const bool ownsun = i < 2 && dz_sky != 0 && dz_sky != 3;    // the shader draws its own sun in these
		orb->alpha = (i >= 2) == night && !ownsun ? FLOAT2FIXED(i == 3 ? .8f / 3 : .8f) : 0;
	}
}

// a box round the camera; the portal's stencil keeps it to the sky
// 1 while the sun is up, 0 once it is well down and the room's own night pictures take over
float SkyFade()
{
	const float height = sinf((SkyHour() - 6.f) / 12.f * 3.14159265f) * .82f;
	const float f = clamp<float>((height + .22f) / .16f, 0.f, 1.f);
	return f * f * (3.f - 2.f * f);
}

void SkyDraw(float style, float fade)
{
	static const float corner[8][3] = { {-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1}, {-1,-1,1}, {1,-1,1}, {1,1,1}, {-1,1,1} };
	static const int face[6][4] = { {0,1,2,3}, {5,4,7,6}, {4,0,3,7}, {1,5,6,2}, {3,2,6,7}, {4,5,1,0} };
	const float a = (SkyHour() - 6.f) / 12.f * 3.14159265f;              // sunrise in the east at 6, set at 18
	GLRenderer->mShaderManager->SetActiveShader(NULL);
	glPushAttrib(GL_ALL_ATTRIB_BITS);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	if (style == 31.f) { glEnable(GL_BLEND); glBlendFunc(GL_DST_COLOR, GL_ZERO); }
	else if (style >= 32.f) { glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); }
	else if (fade < 1.f || sky_in_room) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
	else glDisable(GL_BLEND);
	glUseProgram(skyProgram);
	glUniform1f(skyTimer, (gl_frameMS % 3600000) / 1000.f);
	// added up frame by frame, so changing the wind does not make the clouds jump
	static float drift = 0.f;
	static unsigned lastms = 0;
	const unsigned ms = gl_frameMS;
	if (lastms != 0 && ms - lastms < 1000u) drift += (ms - lastms) / 1000.f * dz_skywind;
	lastms = ms;
	glUniform1f(skyDrift, wx.on ? wx.drift : drift);
	glUniform1f(skyClouds, wx.on ? wx.cloud : dz_rain ? .6f + .4f * dz_skyclouds : float(dz_skyclouds));
	glUniform1f(skyStyle, style);
	glUniform1f(skyFade, fade);
	glUniform1f(skyRoom, sky_in_room ? 1.f : 0.f);
	glUniform3f(skySun, cosf(a), sinf(a) * .82f, -sinf(a) * .57f);
	glBegin(GL_QUADS);
	for (int f = 0; f < 6; f++) for (int k = 0; k < 4; k++)
	{
		const float *v = corner[face[f][k]];
		glVertex3f(v[0] * 1000.f, v[1] * 1000.f, v[2] * 1000.f);
	}
	glEnd();
	glUseProgram(0);
	glPopAttrib();
}
