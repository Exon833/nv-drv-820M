/* Headless GLES 3.0 smoke test for one DRM render node (no X/Wayland needed).
 *
 *   gltest [render node, default: the GF117's by-path node] [--bench]
 *
 * 1. draw: renders a red triangle into an FBO and reads back the centre pixel.
 * 2. tfb:  transform feedback across 2x Pause/Resume must capture ids 0..11
 *          contiguously. This needs correct TFB offset save/restore queries.
 * 3. local: dynamically indexed arrays (local memory) in vertex + fragment shaders.
 * Exit status 0 only if every check passes.
 */
#define _DEFAULT_SOURCE /* realpath */
#include <limits.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int fails;
#define CHECK(c, ...) do { if (c) printf("PASS: " __VA_ARGS__); \
	else { printf("FAIL: " __VA_ARGS__); fails++; } } while (0)

static GLuint shader(GLenum type, const char *src)
{
	GLuint s = glCreateShader(type);
	GLint ok;
	char log[1024];

	glShaderSource(s, 1, &src, NULL);
	glCompileShader(s);
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		glGetShaderInfoLog(s, sizeof(log), NULL, log);
		fprintf(stderr, "shader: %s\n", log);
		exit(2);
	}
	return s;
}

static GLuint program(const char *vs, const char *fs, const char *tfb_varying)
{
	GLuint p = glCreateProgram();
	GLint ok;

	glAttachShader(p, shader(GL_VERTEX_SHADER, vs));
	glAttachShader(p, shader(GL_FRAGMENT_SHADER, fs));
	if (tfb_varying)
		glTransformFeedbackVaryings(p, 1, &tfb_varying, GL_INTERLEAVED_ATTRIBS);
	glLinkProgram(p);
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok) {
		fprintf(stderr, "link failed\n");
		exit(2);
	}
	return p;
}

static const char *fs_red =
	"#version 300 es\nprecision mediump float;\nout vec4 c;\n"
	"void main() { c = vec4(1.0, 0.0, 0.0, 1.0); }\n";

/* one triangle covering the whole viewport */
static const char *vs_full =
	"#version 300 es\n"
	"const vec2 p[3] = vec2[3](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
	"void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static GLuint target(int size)
{
	GLuint tex, fbo;

	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size, size);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	return fbo;
}

/* --bench: ALU-bound fill (scales with core clock) and blit bandwidth (memory clock) */
static void bench(void)
{
	static const char *fs =
		"#version 300 es\nprecision highp float;\nout vec4 c;\n"
		"void main() { vec2 p = gl_FragCoord.xy * 0.001; float a = 0.0;\n"
		"  for (int i = 0; i < 64; i++) a = fract(a * 1.7 + sin(p.x * float(i)) * cos(p.y));\n"
		"  c = vec4(a); }\n";
	enum { S = 2048, DRAWS = 10, BLITS = 40 };
	GLuint src = target(S), dst = target(S);
	double t;
	int i;

	glBindFramebuffer(GL_FRAMEBUFFER, src);
	glViewport(0, 0, S, S);
	glUseProgram(program(vs_full, fs, NULL));
	glDrawArrays(GL_TRIANGLES, 0, 3);       /* warm-up: shader compile, clocks up */
	glFinish();
	t = now();
	for (i = 0; i < DRAWS; i++)
		glDrawArrays(GL_TRIANGLES, 0, 3);
	glFinish();
	printf("bench: alu  %7.1f Mpix/s\n", DRAWS * (double)S * S / (now() - t) / 1e6);

	glBindFramebuffer(GL_READ_FRAMEBUFFER, src);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst);
	glBlitFramebuffer(0, 0, S, S, 0, 0, S, S, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glFinish();
	t = now();
	for (i = 0; i < BLITS; i++)
		glBlitFramebuffer(0, 0, S, S, 0, 0, S, S, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glFinish();
	/* each blit reads and writes S*S*4 bytes */
	printf("bench: blit %7.2f GB/s\n", BLITS * 2.0 * S * S * 4 / (now() - t) / 1e9);
}

static void test_draw(void)
{
	const char *vs = vs_full;
	GLuint fbo, rb;
	GLubyte px[4] = {0};

	glGenRenderbuffers(1, &rb);
	glBindRenderbuffer(GL_RENDERBUFFER, rb);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 64, 64);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
	glViewport(0, 0, 64, 64);
	glClearColor(0, 0, 1, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	glUseProgram(program(vs, fs_red, NULL));
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
	CHECK(px[0] == 255 && px[1] == 0 && px[2] == 0,
	      "draw: centre pixel = %u,%u,%u (want 255,0,0)\n", px[0], px[1], px[2]);
	/* keep the FBO bound: surfaceless contexts have no complete default fb */
}

static void test_tfb_pause_resume(void)
{
	static const char *vs =
		"#version 300 es\nout float v;\n"
		"void main() { v = float(gl_VertexID); gl_Position = vec4(0.0); gl_PointSize = 1.0; }\n";
	enum { N = 16 };
	float init[N], *out;
	GLuint buf, tfo, q, written = 0;
	int i, ok = 1;

	for (i = 0; i < N; i++)
		init[i] = -1.0f;
	glUseProgram(program(vs, fs_red, "v"));
	glGenBuffers(1, &buf);
	glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, buf);
	glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, sizeof(init), init, GL_STATIC_READ);
	glGenTransformFeedbacks(1, &tfo);
	glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, tfo);
	glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
	glGenQueries(1, &q);

	glEnable(GL_RASTERIZER_DISCARD);
	glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q);
	/* Three segments: the 2nd save is the first one where a relative offset
	 * query (bytes since last TFB_BUFFER_OFFSET write) differs from absolute.
	 */
	glBeginTransformFeedback(GL_POINTS);
	glDrawArrays(GL_POINTS, 0, 4);          /* captures 0..3 */
	for (i = 1; i < 3; i++) {
		glPauseTransformFeedback();     /* driver saves the TFB offset */
		glDrawArrays(GL_POINTS, 100, 2);/* not captured */
		glResumeTransformFeedback();    /* driver restores the offset */
		glDrawArrays(GL_POINTS, 4 * i, 4);
	}
	glEndTransformFeedback();
	glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
	glDisable(GL_RASTERIZER_DISCARD);

	glGetQueryObjectuiv(q, GL_QUERY_RESULT, &written);
	CHECK(written == 12, "tfb: primitives written = %u (want 12)\n", written);

	out = glMapBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, sizeof(init), GL_MAP_READ_BIT);
	if (!out) {
		CHECK(0, "tfb: map failed\n");
		return;
	}
	printf("      buffer:");
	for (i = 0; i < N; i++) {
		float want = i < 12 ? (float)i : -1.0f;
		printf(" %g", out[i]);
		ok &= out[i] == want;
	}
	printf("\n");
	glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
	CHECK(ok, "tfb: 2x pause/resume captured 0..11 contiguously\n");
}

/* Dynamically indexed arrays force local memory (l[] / TLS), as in Blender's widget shaders. */
static void test_local_memory(void)
{
	static const char *vs_pts =
		"#version 300 es\nuniform int k;\nflat out uint v;\n"
		"void main() { float a[64]; for (int i = 0; i < 64; i++) a[i] = float((i * k + 3) % 256);\n"
		"  v = uint(a[(gl_VertexID * 5) % 64]);\n"
		"  gl_Position = vec4((float(gl_VertexID) + 0.5) / 32.0 - 1.0, 0.0, 0.0, 1.0);\n"
		"  gl_PointSize = 1.0; }\n";
	static const char *fs_v =
		"#version 300 es\nprecision highp float;\nflat in uint v;\nout vec4 c;\n"
		"void main() { c = vec4(float(v) / 255.0, 0.0, 0.0, 1.0); }\n";
	static const char *fs_loc =
		"#version 300 es\nprecision highp float;\nuniform int k;\nout vec4 c;\n"
		"void main() { float a[64]; for (int i = 0; i < 64; i++) a[i] = float((i * k + 3) % 256);\n"
		"  c = vec4(a[(int(gl_FragCoord.x) * 5) % 64] / 255.0, 0.0, 0.0, 1.0); }\n";
	const struct { const char *name, *vs, *fs; GLenum mode; int count; } pass[] = {
		{ "vertex", vs_pts, fs_v, GL_POINTS, 64 },
		{ "fragment", vs_full, fs_loc, GL_TRIANGLES, 3 },
	};
	GLubyte px[64 * 4];
	int p, x, bad;

	glBindFramebuffer(GL_FRAMEBUFFER, target(64));
	glViewport(0, 0, 64, 1);
	for (p = 0; p < 2; p++) {
		GLuint prog = program(pass[p].vs, pass[p].fs, NULL);

		glUseProgram(prog);
		glUniform1i(glGetUniformLocation(prog, "k"), 7);
		glClearColor(0, 0, 0, 0);
		glClear(GL_COLOR_BUFFER_BIT);
		glDrawArrays(pass[p].mode, 0, pass[p].count);
		glReadPixels(0, 0, 64, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
		for (x = 0, bad = 0; x < 64; x++)
			bad += px[x * 4] != (((x * 5) % 64) * 7 + 3) % 256;
		CHECK(!bad, "local memory (%s shader): %d/64 wrong pixels\n", pass[p].name, bad);
	}

	/* compute uses its own launch path (and TLS setup) */
	static const char *cs =
		"#version 310 es\nlayout(local_size_x = 64) in;\nuniform int k;\n"
		"layout(std430, binding = 0) buffer O { uint o[]; };\n"
		"void main() { float a[64]; for (int i = 0; i < 64; i++) a[i] = float((i * k + 3) % 256);\n"
		"  uint g = gl_GlobalInvocationID.x; o[g] = uint(a[(int(g) * 5) % 64]); }\n";
	enum { N = 256 };
	GLuint s = glCreateShader(GL_COMPUTE_SHADER), prog = glCreateProgram(), buf;
	GLint ok;
	const GLuint *o;

	glShaderSource(s, 1, &cs, NULL);
	glCompileShader(s);
	glAttachShader(prog, s);
	glLinkProgram(prog);
	glGetProgramiv(prog, GL_LINK_STATUS, &ok);
	if (!ok) {
		CHECK(0, "local memory (compute shader): link failed\n");
		return;
	}
	glUseProgram(prog);
	glUniform1i(glGetUniformLocation(prog, "k"), 7);
	glGenBuffers(1, &buf);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
	glBufferData(GL_SHADER_STORAGE_BUFFER, N * 4, NULL, GL_DYNAMIC_READ);
	glDispatchCompute(N / 64, 1, 1);
	glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
	o = glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, N * 4, GL_MAP_READ_BIT);
	for (x = 0, bad = 0; o && x < N; x++)
		bad += o[x] != (GLuint)((((x * 5) % 64) * 7 + 3) % 256);
	if (o)
		glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
	CHECK(o && !bad, "local memory (compute shader): %d/%d wrong values\n", o ? bad : N, N);
}

int main(int argc, char **argv)
{
	const char *arg = "/dev/dri/by-path/pci-0000:08:00.0-render";
	char node[PATH_MAX];
	int do_bench = 0;
	static const EGLint ctx_attr[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE };
	EGLDeviceEXT devs[16];
	EGLDisplay dpy = EGL_NO_DISPLAY;
	EGLContext ctx;
	EGLint n = 0, i;
	/* glvnd's libEGL doesn't export EXT entry points; resolve them at runtime */
	PFNEGLQUERYDEVICESEXTPROC eglQueryDevicesEXT =
		(void *)eglGetProcAddress("eglQueryDevicesEXT");
	PFNEGLQUERYDEVICESTRINGEXTPROC eglQueryDeviceStringEXT =
		(void *)eglGetProcAddress("eglQueryDeviceStringEXT");
	PFNEGLGETPLATFORMDISPLAYEXTPROC eglGetPlatformDisplayEXT =
		(void *)eglGetProcAddress("eglGetPlatformDisplayEXT");

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--bench"))
			do_bench = 1;
		else
			arg = argv[i];
	}
	/* EGL reports canonical /dev/dri/renderD* paths; accept by-path links too */
	if (!realpath(arg, node))
		return fprintf(stderr, "%s: no such device\n", arg), 2;
	if (!eglQueryDevicesEXT || !eglQueryDeviceStringEXT || !eglGetPlatformDisplayEXT)
		return fprintf(stderr, "EGL device extensions missing\n"), 2;
	if (!eglQueryDevicesEXT(16, devs, &n))
		return fprintf(stderr, "eglQueryDevicesEXT failed\n"), 2;
	for (i = 0; i < n; i++) {
		const char *rn = eglQueryDeviceStringEXT(devs[i], EGL_DRM_RENDER_NODE_FILE_EXT);
		if (rn && !strcmp(rn, node))
			dpy = eglGetPlatformDisplayEXT(EGL_PLATFORM_DEVICE_EXT, devs[i], NULL);
	}
	if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL))
		return fprintf(stderr, "no EGL device for %s\n", node), 2;
	eglBindAPI(EGL_OPENGL_ES_API);
	ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctx_attr);
	if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx))
		return fprintf(stderr, "context creation failed: 0x%x\n", eglGetError()), 2;

	printf("renderer: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
	test_draw();
	test_tfb_pause_resume();
	test_local_memory();
	if (do_bench)
		bench();
	if (glGetError() != GL_NO_ERROR)
		CHECK(0, "GL error raised\n");
	printf("%s (%d failure%s)\n", fails ? "FAILED" : "OK", fails, fails == 1 ? "" : "s");
	eglTerminate(dpy);
	return fails ? 1 : 0;
}
