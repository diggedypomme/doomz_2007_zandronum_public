// Rain01 prototype: rain drawn by the renderer, no actors. Included by gl_scene.cpp.
// dz_rain  0 off, 1 (the old spawned rain, done by ACS), 2 screen shader, 3 curtains, 4 drops
#include <math.h>
#include <chrono>

CVAR(Int, dz_rain, 0, 0)
CVAR(Float, dz_rainamount, 1.f, 0)
CVAR(Bool, dz_rainsplash, true, 0)
CVAR(Bool, dz_rainbench, false, 0)
CVAR(Bool, dz_puddles, true, 0)      // wet ground on the road maps (needs Rain01's wet.pk3)

CVAR(Int, dz_rainstyle, 2, 0)        // how rain from the shared weather is drawn: 2, 3 or 4

bool WeatherOn();
float WeatherRain();
float WeatherWet();

// the player's own settings, unless the shared weather is running: then it says whether and how hard it rains
static int RainStyle() { return !WeatherOn() ? *dz_rain : WeatherRain() > .02f ? *dz_rainstyle : 0; }
static float RainAmount() { return !WeatherOn() ? *dz_rainamount : dz_rainamount * WeatherRain() * 1.8f; }

// frame rate and the processor time spent drawing rain, logged every four seconds
static double RainSpent, RainDrawn, RainFrameStart;
static double RainNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void RainBench()
{
	static double start = 0; static int frames = 0;
	if (!dz_rainbench) return;
	const double now = RainNow();
	if (start == 0) start = now;
	glFinish();                                   // wait for the graphics card, so its time is counted
	if (RainFrameStart) RainDrawn += RainNow() - RainFrameStart;
	RainFrameStart = 0;
	frames++;
	if (now - start >= 4)
	{
		Printf("BENCH fps %.1f rainms %.3f drawms %.3f\n", frames / (now - start), RainSpent * 1000 / frames, RainDrawn * 1000 / frames);
		start = now; frames = 0; RainSpent = RainDrawn = 0;
	}
}

static const char *rainVertex =
"void main() { gl_TexCoord[0] = gl_MultiTexCoord0; gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; }";

// u,v: across and up, in "rain units"; a streak is a thin bright dash that slides down
static const char *rainFragment =
"uniform float timer; uniform float amount; uniform float screen;\n"
"float hash(float n) { return fract(sin(n * 127.1) * 43758.5453); }\n"
"float layer(vec2 p, float wide, float tall, float speed) {\n"
"  p.x += p.y * -0.08;\n"                                        // wind
"  float c = floor(p.x / wide); float r = hash(c);\n"
"  float y = fract((p.y + timer * speed * (0.8 + 0.4 * r)) / tall + r * 7.3);\n"
"  float x = abs(fract(p.x / wide) - 0.2 - 0.6 * hash(c + 3.1)) * wide;\n"
"  float on = step(hash(c + floor((p.y + timer * speed * (0.8 + 0.4 * r)) / tall + r * 7.3) * 11.7), 0.45 * amount);\n"
"  return on * (1.0 - smoothstep(0.25, 0.9, x)) * smoothstep(0.0, 0.05, y) * (1.0 - smoothstep(0.05, 0.3, y));\n"
"}\n"
"void main() {\n"
"  vec2 p = screen > 0.5 ? gl_FragCoord.xy : gl_TexCoord[0].xy;\n"
"  float a;\n"
"  if (screen > 0.5) a = 0.45 * layer(p, 14.0, 260.0, 1500.0) + 0.3 * layer(p + 37.0, 9.0, 170.0, 1000.0) + 0.18 * layer(p + 91.0, 6.0, 110.0, 650.0);\n"
"  else a = 0.55 * layer(p, 11.0, 120.0, 620.0);\n"
"  if (a < 0.01) discard;\n"
"  gl_FragColor = vec4(0.72, 0.78, 0.9, a);\n"
"}\n";

static GLuint rainProgram;
static bool rainTried;
static GLint rainTimer, rainAmount, rainScreen;

static bool RainShader()
{
	if (!rainTried)
	{
		rainTried = true;
		GLuint program = glCreateProgram();
		const char *source[2] = { rainVertex, rainFragment };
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
		if (!linked) Printf("Rain shader did not link\n");
		else
		{
			rainProgram = program;
			rainTimer = glGetUniformLocation(program, "timer");
			rainAmount = glGetUniformLocation(program, "amount");
			rainScreen = glGetUniformLocation(program, "screen");
		}
	}
	return rainProgram != 0;
}

// called when the renderer is torn down (a video mode change deletes the OpenGL context)
void RainRelease()
{
	if (rainProgram) glDeleteProgram(rainProgram);
	rainProgram = 0;
	rainTried = false;
}

static float RainTime() { return (gl_frameMS % 600000) / 1000.f; }

bool rain_window;      // drawing inside a cabin window: the portal stencil must stay on

static void RainBegin(bool depth)
{
	GLRenderer->mShaderManager->SetActiveShader(NULL);
	glPushAttrib(GL_ALL_ATTRIB_BITS);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	if (!rain_window) glDisable(GL_STENCIL_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	if (depth) { glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); }
	else glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
}

static void RainEnd()
{
	glUseProgram(0);
	glPopAttrib();
}

static void RainUse(bool screen)
{
	glUseProgram(rainProgram);
	glUniform1f(rainTimer, RainTime());
	glUniform1f(rainAmount, RainAmount());
	glUniform1f(rainScreen, screen ? 1.f : 0.f);
}

// Vehicle cabins are rooms away from the map with a VehicleViewpoint in the middle. No rain in the room
// itself; it is drawn in the view out of the windows instead (RainWindow).
static bool RainInCabin()
{
	struct Mark { fixed_t x, y; };
	static TArray<Mark> marks;
	static FString map;
	static int checked = -1;
	if (map.Compare(level.mapname) != 0 || level.time < checked || checked < 0 || level.time - checked > 35)
	{
		map = level.mapname;
		checked = level.time;
		marks.Clear();
		const PClass *cls = PClass::FindClass("VehicleViewpoint");
		if (cls != NULL)
		{
			TThinkerIterator<AActor> it;
			while (AActor *a = it.Next())
				if (a->IsKindOf(cls)) { Mark m = { a->x, a->y }; marks.Push(m); }
		}
	}
	for (unsigned i = 0; i < marks.Size(); i++)
		if (abs(marks[i].x - viewx) < 100 * FRACUNIT && abs(marks[i].y - viewy) < 100 * FRACUNIT) return true;
	return false;
}

// 2: one rectangle over the whole view. Cheapest; knows nothing about roofs.
static bool RainUnderRoof();
static void RainScreen()
{
	if (RainStyle() != 2 || !RainShader()) { RainBench(); return; }
	if (!rain_window && (RainInCabin() || RainUnderRoof())) { RainBench(); return; }
	const double began = RainNow();
	RainBegin(false);
	RainUse(true);
	glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
	glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
	glBegin(GL_QUADS);
	glVertex2f(-1, -1); glVertex2f(1, -1); glVertex2f(1, 1); glVertex2f(-1, 1);
	glEnd();
	glPopMatrix();
	glMatrixMode(GL_PROJECTION); glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	RainEnd();
	RainSpent += RainNow() - began;
	if (!rain_window) RainBench();
}

// 3: three see-through cylinders round the player. Walls in front hide them.
static void RainCurtains()
{
	if (!RainShader()) return;
	const float cx = FIXED2FLOAT(viewx), cy = FIXED2FLOAT(viewy), cz = FIXED2FLOAT(viewz);
	static const float radius[3] = { 96.f, 220.f, 480.f };
	RainBegin(true);
	RainUse(false);
	for (int r = 2; r >= 0; r--)
	{
		glBegin(GL_QUAD_STRIP);
		for (int i = 0; i <= 64; i++)
		{
			float a = i * 6.2831853f / 64, u = a * radius[r] + r * 517.f;
			float x = cx + cosf(a) * radius[r], y = cy + sinf(a) * radius[r];
			glTexCoord2f(u, cz - 200); glVertex3f(x, cz - 200, y);
			glTexCoord2f(u, cz + 260); glVertex3f(x, cz + 260, y);
		}
		glEnd();
	}
	RainEnd();
}

// 4: drops at fixed places in the world. A column only has rain if the sky is above it,
// and it ends on the floor (or on the top of a 3D floor), where it splashes.
struct RainColumn { bool open; float floor; };

static float RainHash(int x, int y, int i)
{
	unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)i * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return ((h ^ (h >> 16)) & 0xffffff) / 16777216.f;
}

// roofs of model buildings, from the lump DZROOFS: x y angle, then the model's xmin xmax ymin ymax top
struct RainRoof { float x, y, c, s, x0, x1, y0, y1, top; };
static TArray<RainRoof> RainRoofs, BaseRoofs;
static unsigned rainMap = 1;      // counts map loads, to drop what was remembered about the last one
static void RefreshCover()
{
    RainRoofs=BaseRoofs;
    TThinkerIterator<AActor> it;
    const PClass *tent=PClass::FindClass("ZCBuilt6");
    while(AActor *a=it.Next())
    {
        if(tent && a->IsKindOf(tent))
        {
            float ang=float(a->angle)*1.46291808e-9f;
            RainRoof r={FIXED2FLOAT(a->x),FIXED2FLOAT(a->y),cosf(ang),sinf(ang),-48,48,-48,48,FIXED2FLOAT(a->z)+72.f};
            RainRoofs.Push(r);
        }
        else if(a->tid==31001 && !strncmp(a->GetClass()->TypeName.GetChars(),"DZCompact",9))
        {
            for(unsigned i=0;i<RainRoofs.Size();i++)
                if(fabsf(RainRoofs[i].x-FIXED2FLOAT(a->x))<1.f && fabsf(RainRoofs[i].y-FIXED2FLOAT(a->y))<1.f)
                    RainRoofs[i].top=-32768.f;
        }
    }
}

static void RainLoadRoofs()
{
	static bool loaded = false;
	static FString map;
	static int tick=-1;
    if (loaded && map.Compare(level.mapname) == 0) {
        if(level.time<tick || level.time-tick>=16) { tick=level.time; RefreshCover(); }
        return;
    }
    tick=level.time;
    BaseRoofs.Clear();
	loaded = true;
	map = level.mapname;
	rainMap++;
	RainRoofs.Clear();
	FString roofName;
    roofName.Format("DZRF%02d",level.levelnum);
    int lump = Wads.CheckNumForName(roofName.GetChars());
    if(lump<0) lump=Wads.CheckNumForName("DZROOFS");
	if (lump < 0) return;
	FScanner sc(lump);
	float v[8];
	while (sc.GetFloat())
	{
		v[0] = float(sc.Float);
		for (int i = 1; i < 8; i++) { sc.MustGetFloat(); v[i] = float(sc.Float); }
		RainRoof r;
		r.x = v[0]; r.y = v[1];
		r.c = cosf(v[2] * 0.0174533f); r.s = sinf(v[2] * 0.0174533f);
		r.x0 = v[3]; r.x1 = v[4]; r.y0 = v[5]; r.y1 = v[6];
		r.top = v[7] + FIXED2FLOAT(P_PointInSector(FLOAT2FIXED(r.x), FLOAT2FIXED(r.y))->floorplane.ZatPoint(FLOAT2FIXED(r.x), FLOAT2FIXED(r.y)));
		BaseRoofs.Push(r);
	}
    RefreshCover();
}

static RainColumn RainAt(float x, float y, const TArray<RainRoof> &roofs)
{
	const fixed_t fx = FLOAT2FIXED(x), fy = FLOAT2FIXED(y);
	sector_t *sec = P_PointInSector(fx, fy);
	RainColumn c;
	c.open = sec->GetTexture(sector_t::ceiling) == skyflatnum;
	fixed_t floor = sec->floorplane.ZatPoint(fx, fy);
#ifdef _3DFLOORS
	for (unsigned i = 0; i < sec->e->XFloor.ffloors.Size(); i++)
	{
		F3DFloor *rover = sec->e->XFloor.ffloors[i];
		if ((rover->flags & (FF_EXISTS | FF_SOLID)) == (FF_EXISTS | FF_SOLID))
			floor = MAX(floor, rover->top.plane->ZatPoint(fx, fy));
	}
#endif
	c.floor = FIXED2FLOAT(floor);
	for (unsigned i = 0; i < roofs.Size(); i++)
	{
		const RainRoof &r = roofs[i];
		const float dx = x - r.x, dy = y - r.y, lx = dx * r.c + dy * r.s, ly = dy * r.c - dx * r.s;
		if (lx >= r.x0 && lx <= r.x1 && ly >= r.y0 && ly <= r.y1 && r.top > c.floor) c.floor = r.top;
	}
	return c;
}

// Floors and roofs hardly ever move, so each drop position is looked up once in a while rather than every
// frame. The ages differ from place to place so they do not all come due together.
struct RainCached { int ix, iy, tic; unsigned map; RainColumn column; };
static RainCached rainCache[64][64][16];
static TArray<RainRoof> rainNear;

static RainColumn RainCachedAt(int ix, int iy, int i, float x, float y)
{
	RainCached &c = rainCache[ix & 63][iy & 63][i];
	const int age = level.time - c.tic;
	if (c.map != rainMap || c.ix != ix || c.iy != iy || age < 0 || age > 16 + ((ix * 5 + iy * 3 + i) & 7))
	{
		c.ix = ix; c.iy = iy; c.tic = level.time; c.map = rainMap;
		c.column = RainAt(x, y, rainNear);
	}
	return c.column;
}

static bool RainUnderRoof()
{
    RainLoadRoofs();
    RainColumn col=RainAt(FIXED2FLOAT(viewx),FIXED2FLOAT(viewy),RainRoofs);
    return !col.open || col.floor > FIXED2FLOAT(viewz);
}

// splashes are only drawn within 320, so without falling drops nothing further away is looked at
static void RainDrops(bool falling)      // without falling drops: just their splashes, for settings 2 and 3
{
	const float cell = 48.f, reach = falling ? 640.f : 320.f, speed = 800.f, length = 26.f;
	const float cx = FIXED2FLOAT(viewx), cy = FIXED2FLOAT(viewy), cz = FIXED2FLOAT(viewz);
	const float t = RainTime();
	const int drops = clamp<int>((int)(4 * RainAmount() + .5f), 1, 16);
	const int gx = (int)floorf(cx / cell), gy = (int)floorf(cy / cell), n = (int)(reach / cell);

	RainLoadRoofs();
	rainNear.Clear();
	for (unsigned i = 0; i < RainRoofs.Size(); i++)
	{
		const RainRoof &r = RainRoofs[i];
		const float wide = reach + MAX(fabsf(r.x0), fabsf(r.x1)) + MAX(fabsf(r.y0), fabsf(r.y1));
		if (fabsf(r.x - cx) < wide && fabsf(r.y - cy) < wide) rainNear.Push(r);
	}
	RainBegin(true);
	glUseProgram(0);
	glLineWidth(1.5f);
	glBegin(GL_LINES);
	for (int ix = gx - n; ix <= gx + n; ix++) for (int iy = gy - n; iy <= gy + n; iy++)
	{
		for (int i = 0; i < drops; i++)
		{
			const float x = (ix + RainHash(ix, iy, i * 3)) * cell, y = (iy + RainHash(ix, iy, i * 3 + 1)) * cell;
			const float dx = x - cx, dy = y - cy, far2 = dx * dx + dy * dy;
			if (far2 > reach * reach) continue;
			const RainColumn c = RainCachedAt(ix, iy, i, x, y);
			if (!c.open) continue;
			const float tall = 512.f * (1 + (int)(MAX(0.f, cz - c.floor) / 512.f));
			float h = fmodf(RainHash(ix, iy, i * 3 + 2) * tall - t * speed, tall);
			if (h < 0) h += tall;
			const float fade = 1.f - far2 / (640.f * 640.f);
			const float z = c.floor + h;
			if (falling)
			{
				glColor4f(.72f, .78f, .9f, 0.f);          glVertex3f(x - 2.5f, z + length, y);
				glColor4f(.72f, .78f, .9f, .55f * fade);  glVertex3f(x, z, y);
			}
			const float since = (tall - h) / speed;   // seconds since this drop last hit the floor
			if (dz_rainsplash && since < .12f && far2 < 320.f * 320.f)
			{
				const float s = .5f + since * 24.f, a = (.55f - since * 4.f) * fade, up = c.floor + .5f;
				glColor4f(.8f, .85f, .95f, a);
				for (int k = 0; k < 6; k++)
				{
					const float p = k * 1.0472f, q = (k + 1) * 1.0472f;
					glVertex3f(x + cosf(p) * s, up, y + sinf(p) * s);
					glVertex3f(x + cosf(q) * s, up, y + sinf(q) * s);
				}
			}
		}
	}
	glEnd();
	RainEnd();
}

static void RainWorld()
{
	const double began = RainNow();
	// the wet ground shader reads these from a light the game does not otherwise use
	const GLfloat wet[4] = { !dz_puddles ? 0.f : WeatherOn() ? WeatherWet() : 1.f, RainStyle() ? 1.f : 0.f, 0.f, 1.f };
	glLightfv(GL_LIGHT7, GL_AMBIENT, wet);
	if (!RainStyle() || (!rain_window && (RainInCabin() || RainUnderRoof()))) return;
	if (RainStyle() == 3) RainCurtains();
	if (RainStyle() == 4) RainDrops(true);
	else if ((RainStyle() == 2 || RainStyle() == 3) && dz_rainsplash) RainDrops(false);
	RainSpent += RainNow() - began;
}

// called by the window portal of a vehicle cabin, with the camera out at the vehicle
void RainWindow()
{
	rain_window = true;
	RainWorld();
	if (RainStyle() == 2) RainScreen();
	rain_window = false;
}
