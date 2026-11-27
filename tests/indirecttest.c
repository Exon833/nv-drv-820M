/* Indirect draw + gl_BaseInstanceARB test (desktop GL 4.3 core, headless EGL).
 * Mirrors Blender's draw manager: a compute shader writes a DrawElementsIndirectCommand
 * into an SSBO at byte offset 0x20, glMemoryBarrier(GL_COMMAND_BARRIER_BIT), then
 * glDrawElementsIndirect from it; the vertex shader fetches per-instance data from an SSBO
 * at gl_BaseInstanceARB + gl_InstanceID. Variant "cpu" fills the command with glBufferSubData.
 *
 *   indirecttest [render node, default: the GF117's by-path node]
 * Exit status 0 only if every iteration draws the expected colours.
 */
#define _DEFAULT_SOURCE /* realpath */
#define GL_GLEXT_PROTOTYPES
#include <limits.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static GLuint shader(GLenum type, const char *src)
{
	GLuint s = glCreateShader(type);
	GLint ok;
	char log[2048];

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

static GLuint link(GLuint a, GLuint b)
{
	GLuint p = glCreateProgram();
	GLint ok;

	glAttachShader(p, a);
	if (b)
		glAttachShader(p, b);
	glLinkProgram(p);
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok) {
		fprintf(stderr, "link failed\n");
		exit(2);
	}
	return p;
}

/* writes {count 3, instances 2, first 0, basevertex 0, baseinstance b} at uint 8 (byte 0x20) */
static const char *cs =
	"#version 430\nlayout(local_size_x = 1) in;\nuniform uint b;\n"
	"layout(std430, binding = 3) buffer Cmd { uint cmd[]; };\n"
	"void main() { cmd[8] = 3u; cmd[9] = 2u; cmd[10] = 0u; cmd[11] = 0u; cmd[12] = b; }\n";
/* instance 0 covers the left half, instance 1 the right half; colour from SSBO */
static const char *vs =
	"#version 430\n#extension GL_ARB_shader_draw_parameters : require\n"
	"layout(std430, binding = 0) readonly buffer Data { vec4 col[]; };\n"
	"flat out vec4 c;\n"
	"void main() {\n"
	"  const vec2 p[3] = vec2[3](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
	"  vec2 q = p[gl_VertexID]; q.x = q.x * 0.5 - 0.5 + float(gl_InstanceID);\n"
	"  c = col[gl_BaseInstanceARB + gl_InstanceID];\n"
	"  gl_Position = vec4(q, 0.0, 1.0); }\n";
static const char *fs =
	"#version 430\nflat in vec4 c;\nout vec4 o;\nvoid main() { o = c; }\n";

int main(int argc, char **argv)
{
	const char *arg = argc > 1 ? argv[1] : "/dev/dri/by-path/pci-0000:08:00.0-render";
	char node[PATH_MAX];
	static const EGLint ctx_attr[] = {
		EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3,
		EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
	PFNEGLQUERYDEVICESEXTPROC qd = (void *)eglGetProcAddress("eglQueryDevicesEXT");
	PFNEGLQUERYDEVICESTRINGEXTPROC qs = (void *)eglGetProcAddress("eglQueryDeviceStringEXT");
	PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
	EGLDeviceEXT devs[16];
	EGLDisplay dpy = EGL_NO_DISPLAY;
	EGLint n = 0, i;
	enum { NCOL = 64, ITERS = 200 };
	float col[NCOL * 4];
	GLuint pc, pd, cmdbuf, databuf, ebo, vao, fbo, rb;
	static const GLushort idx[3] = { 0, 1, 2 };
	int fails = 0, v, it;

	if (!realpath(arg, node) || !qd || !qs || !gpd || !qd(16, devs, &n))
		return fprintf(stderr, "no EGL device support / bad node %s\n", arg), 2;
	for (i = 0; i < n; i++) {
		const char *rn = qs(devs[i], EGL_DRM_RENDER_NODE_FILE_EXT);
		if (rn && !strcmp(rn, node))
			dpy = gpd(EGL_PLATFORM_DEVICE_EXT, devs[i], NULL);
	}
	if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API))
		return fprintf(stderr, "no EGL display for %s\n", node), 2;
	EGLContext ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctx_attr);
	if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx))
		return fprintf(stderr, "GL 4.3 core context failed: 0x%x\n", eglGetError()), 2;
	printf("renderer: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

	pc = link(shader(GL_COMPUTE_SHADER, cs), 0);
	pd = link(shader(GL_VERTEX_SHADER, vs), shader(GL_FRAGMENT_SHADER, fs));
	for (i = 0; i < NCOL; i++) {            /* colour i = (i*4, 255-i*4, i&1 ? 255 : 0) */
		col[i * 4 + 0] = (i * 4) / 255.0f;
		col[i * 4 + 1] = (255 - i * 4) / 255.0f;
		col[i * 4 + 2] = (i & 1) ? 1.0f : 0.0f;
		col[i * 4 + 3] = 1.0f;
	}
	glGenBuffers(1, &databuf);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, databuf);
	glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(col), col, GL_STATIC_DRAW);
	glGenBuffers(1, &cmdbuf);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, cmdbuf);
	glBufferData(GL_SHADER_STORAGE_BUFFER, 64, NULL, GL_DYNAMIC_DRAW);
	glGenVertexArrays(1, &vao);
	glBindVertexArray(vao);
	glGenBuffers(1, &ebo);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
	glGenRenderbuffers(1, &rb);
	glBindRenderbuffer(GL_RENDERBUFFER, rb);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 64, 64);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
	glViewport(0, 0, 64, 64);

	for (v = 0; v < 2; v++) {               /* 0: compute writes the command, 1: CPU does */
		int bad = 0;

		for (it = 0; it < ITERS; it++) {
			GLuint b = (GLuint)(it % (NCOL - 1));
			GLubyte px[2][4];

			if (v == 0) {
				glUseProgram(pc);
				glUniform1ui(glGetUniformLocation(pc, "b"), b);
				glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, cmdbuf);
				glDispatchCompute(1, 1, 1);
				glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
				glMemoryBarrier(GL_COMMAND_BARRIER_BIT);
			} else {
				GLuint c[5] = { 3, 2, 0, 0, b };

				glBindBuffer(GL_SHADER_STORAGE_BUFFER, cmdbuf);
				glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0x20, sizeof(c), c);
			}
			glClearColor(0, 0, 0, 0);
			glClear(GL_COLOR_BUFFER_BIT);
			glUseProgram(pd);
			glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, databuf);
			glBindBuffer(GL_DRAW_INDIRECT_BUFFER, cmdbuf);
			glDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, (void *)0x20);
			glReadPixels(16, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[0]);
			glReadPixels(48, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[1]);
			for (i = 0; i < 2; i++) {
				unsigned e = b + i;

				if (px[i][0] != e * 4 || px[i][1] != 255 - e * 4 || px[i][2] != ((e & 1) ? 255 : 0)) {
					if (bad++ < 3)
						printf("  iter %d instance %d: got %u,%u,%u want %u,%u,%u\n", it, i,
						       px[i][0], px[i][1], px[i][2], e * 4, 255 - e * 4,
						       (e & 1) ? 255 : 0);
				}
			}
		}
		printf("%s: %s indirect + gl_BaseInstanceARB: %d/%d wrong\n", bad ? "FAIL" : "PASS",
		       v ? "cpu-written" : "compute-written", bad, ITERS * 2);
		fails += !!bad;
	}
	if (glGetError() != GL_NO_ERROR) {
		printf("FAIL: GL error\n");
		fails++;
	}
	printf("%s\n", fails ? "FAILED" : "OK");
	eglTerminate(dpy);
	return fails ? 1 : 0;
}
