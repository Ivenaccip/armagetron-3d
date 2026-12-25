// Included before every FTGL source file.
// FTGL makes its glyph texture as wide as the GPU allows. Mali GPUs answer 16383; the rows of
// such a texture end off the 4 byte alignment OpenGL expects, and the driver reads past the
// end of the buffer and crashes. 4096 is enough, FTGL starts another line of glyphs then.
#pragma once
#include <GL/gl.h>
#include <GL/glu.h> // FTGL leaves it out if gl.h is there already

static inline void ftgl_GetIntegerv( GLenum name, GLint * value )
{
    glGetIntegerv( name, value );
    if ( name == GL_MAX_TEXTURE_SIZE && *value > 4096 )
        *value = 4096;
}
#define glGetIntegerv ftgl_GetIntegerv
