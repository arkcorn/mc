// Minimal OpenGL 3.3 core loader. We define our own types/enums/function
// pointers and resolve them through the window system at startup, so the
// project needs no GLEW/glad and never includes the system GL headers.
#pragma once
#include <cstddef>

typedef unsigned int   GLenum;
typedef unsigned int   GLbitfield;
typedef unsigned int   GLuint;
typedef int            GLint;
typedef int            GLsizei;
typedef unsigned char  GLboolean;
typedef signed char    GLbyte;
typedef short          GLshort;
typedef unsigned char  GLubyte;
typedef unsigned short GLushort;
typedef float          GLfloat;
typedef double         GLdouble;
typedef char           GLchar;
typedef void           GLvoid;
typedef ptrdiff_t      GLsizeiptr;
typedef ptrdiff_t      GLintptr;

#define GL_FALSE                  0
#define GL_TRUE                   1
#define GL_DEPTH_BUFFER_BIT       0x00000100
#define GL_COLOR_BUFFER_BIT       0x00004000
#define GL_POINTS                 0x0000
#define GL_LINES                  0x0001
#define GL_TRIANGLES              0x0004
#define GL_LESS                   0x0201
#define GL_EQUAL                  0x0202
#define GL_LEQUAL                 0x0203
#define GL_ALWAYS                 0x0207
#define GL_ZERO                   0
#define GL_ONE                    1
#define GL_SRC_COLOR              0x0300
#define GL_ONE_MINUS_SRC_COLOR    0x0301
#define GL_SRC_ALPHA              0x0302
#define GL_ONE_MINUS_SRC_ALPHA    0x0303
#define GL_DST_ALPHA              0x0304
#define GL_ONE_MINUS_DST_ALPHA    0x0305
#define GL_DST_COLOR              0x0306
#define GL_ONE_MINUS_DST_COLOR    0x0307
#define GL_FRONT                  0x0404
#define GL_BACK                   0x0405
#define GL_CW                     0x0900
#define GL_CCW                    0x0901
#define GL_CULL_FACE              0x0B44
#define GL_DEPTH_TEST             0x0B71
#define GL_BLEND                  0x0BE2
#define GL_VIEWPORT               0x0BA2
#define GL_UNPACK_ALIGNMENT       0x0CF5
#define GL_PACK_ALIGNMENT         0x0D05
#define GL_TEXTURE_2D             0x0DE1
#define GL_BYTE                   0x1400
#define GL_UNSIGNED_BYTE          0x1401
#define GL_SHORT                  0x1402
#define GL_UNSIGNED_SHORT         0x1403
#define GL_INT                    0x1404
#define GL_UNSIGNED_INT           0x1405
#define GL_FLOAT                  0x1406
#define GL_RGB                    0x1907
#define GL_RGBA                   0x1908
#define GL_VENDOR                 0x1F00
#define GL_RENDERER               0x1F01
#define GL_VERSION                0x1F02
#define GL_NEAREST                0x2600
#define GL_LINEAR                 0x2601
#define GL_TEXTURE_MAG_FILTER     0x2800
#define GL_TEXTURE_MIN_FILTER     0x2801
#define GL_TEXTURE_WRAP_S         0x2802
#define GL_TEXTURE_WRAP_T         0x2803
#define GL_REPEAT                 0x2901
#define GL_CLAMP_TO_EDGE          0x812F
#define GL_RGBA8                  0x8058
#define GL_POLYGON_OFFSET_FILL    0x8037
#define GL_MULTISAMPLE            0x809D
#define GL_TEXTURE0               0x84C0
#define GL_ARRAY_BUFFER           0x8892
#define GL_ELEMENT_ARRAY_BUFFER   0x8893
#define GL_STREAM_DRAW            0x88E0
#define GL_STATIC_DRAW            0x88E4
#define GL_DYNAMIC_DRAW           0x88E8
#define GL_FRAGMENT_SHADER        0x8B30
#define GL_VERTEX_SHADER          0x8B31
#define GL_COMPILE_STATUS         0x8B81
#define GL_LINK_STATUS            0x8B82
#define GL_INFO_LOG_LENGTH        0x8B84

#define MC_GL_FUNCS(X) \
  X(void,           ActiveTexture,            (GLenum texture)) \
  X(void,           AttachShader,             (GLuint program, GLuint shader)) \
  X(void,           BindBuffer,               (GLenum target, GLuint buffer)) \
  X(void,           BindTexture,              (GLenum target, GLuint texture)) \
  X(void,           BindVertexArray,          (GLuint array)) \
  X(void,           BlendFunc,                (GLenum sfactor, GLenum dfactor)) \
  X(void,           BufferData,               (GLenum target, GLsizeiptr size, const void* data, GLenum usage)) \
  X(void,           BufferSubData,            (GLenum target, GLintptr offset, GLsizeiptr size, const void* data)) \
  X(void,           Clear,                    (GLbitfield mask)) \
  X(void,           ClearColor,               (GLfloat r, GLfloat g, GLfloat b, GLfloat a)) \
  X(void,           CompileShader,            (GLuint shader)) \
  X(GLuint,         CreateProgram,            (void)) \
  X(GLuint,         CreateShader,             (GLenum type)) \
  X(void,           CullFace,                 (GLenum mode)) \
  X(void,           DeleteBuffers,            (GLsizei n, const GLuint* buffers)) \
  X(void,           DeleteProgram,            (GLuint program)) \
  X(void,           DeleteShader,             (GLuint shader)) \
  X(void,           DeleteTextures,           (GLsizei n, const GLuint* textures)) \
  X(void,           DeleteVertexArrays,       (GLsizei n, const GLuint* arrays)) \
  X(void,           DepthFunc,                (GLenum func)) \
  X(void,           DepthMask,                (GLboolean flag)) \
  X(void,           Disable,                  (GLenum cap)) \
  X(void,           DisableVertexAttribArray, (GLuint index)) \
  X(void,           DrawArrays,               (GLenum mode, GLint first, GLsizei count)) \
  X(void,           DrawElements,             (GLenum mode, GLsizei count, GLenum type, const void* indices)) \
  X(void,           Enable,                   (GLenum cap)) \
  X(void,           EnableVertexAttribArray,  (GLuint index)) \
  X(void,           FrontFace,                (GLenum mode)) \
  X(void,           GenBuffers,               (GLsizei n, GLuint* buffers)) \
  X(void,           GenTextures,              (GLsizei n, GLuint* textures)) \
  X(void,           GenVertexArrays,          (GLsizei n, GLuint* arrays)) \
  X(GLenum,         GetError,                 (void)) \
  X(void,           GetIntegerv,              (GLenum pname, GLint* data)) \
  X(void,           GetProgramInfoLog,        (GLuint program, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
  X(void,           GetProgramiv,             (GLuint program, GLenum pname, GLint* params)) \
  X(void,           GetShaderInfoLog,         (GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
  X(void,           GetShaderiv,              (GLuint shader, GLenum pname, GLint* params)) \
  X(const GLubyte*, GetString,                (GLenum name)) \
  X(GLint,          GetUniformLocation,       (GLuint program, const GLchar* name)) \
  X(void,           LineWidth,                (GLfloat width)) \
  X(void,           LinkProgram,              (GLuint program)) \
  X(void,           PixelStorei,              (GLenum pname, GLint param)) \
  X(void,           PolygonOffset,            (GLfloat factor, GLfloat units)) \
  X(void,           ReadPixels,               (GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels)) \
  X(void,           ShaderSource,             (GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length)) \
  X(void,           TexImage2D,               (GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels)) \
  X(void,           TexParameteri,            (GLenum target, GLenum pname, GLint param)) \
  X(void,           TexSubImage2D,            (GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void* pixels)) \
  X(void,           Uniform1f,                (GLint location, GLfloat v0)) \
  X(void,           Uniform1i,                (GLint location, GLint v0)) \
  X(void,           Uniform2f,                (GLint location, GLfloat v0, GLfloat v1)) \
  X(void,           Uniform3f,                (GLint location, GLfloat v0, GLfloat v1, GLfloat v2)) \
  X(void,           Uniform4f,                (GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3)) \
  X(void,           UniformMatrix4fv,         (GLint location, GLsizei count, GLboolean transpose, const GLfloat* value)) \
  X(void,           UseProgram,               (GLuint program)) \
  X(void,           VertexAttribIPointer,     (GLuint index, GLint size, GLenum type, GLsizei stride, const void* pointer)) \
  X(void,           VertexAttribPointer,      (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer)) \
  X(void,           Viewport,                 (GLint x, GLint y, GLsizei width, GLsizei height))

#define MC_GL_DECLARE(ret, name, args) \
  typedef ret (*PFNgl##name)args;      \
  extern PFNgl##name gl##name;
MC_GL_FUNCS(MC_GL_DECLARE)
#undef MC_GL_DECLARE

typedef void (*GLProcAddr)(void);
// getProc is glfwGetProcAddress (or equivalent). Returns false if any
// function failed to resolve.
bool loadGL(GLProcAddr (*getProc)(const char*));
