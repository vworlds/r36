// simwindow_x11.c - shows the laptop window without taking the keyboard. (Apart from simwindow.c: X11's names clash with
// raylib's.)
#if defined(R36_TARGET_DESKTOP)
#include <X11/Xatom.h>
#include <X11/Xlib.h>

typedef struct GLFWwindow GLFWwindow;   // from GLFW, inside raylib
extern GLFWwindow *glfwGetCurrentContext(void);
extern void glfwSetWindowAttrib(GLFWwindow *window, int attrib, int value);
#define GLFW_FOCUS_ON_SHOW 0x0002000C

// Call while the window is hidden. A user time of 0 tells the desktop not to give a new window the focus
// (_NET_WM_USER_TIME, Extended Window Manager Hints); clicking it focuses it as usual.
void R36InternalNoFocus(unsigned long window) {
    glfwSetWindowAttrib(glfwGetCurrentContext(), GLFW_FOCUS_ON_SHOW, 0);
    Display *d = XOpenDisplay(NULL);
    if (!d) return;
    unsigned long never = 0;
    XChangeProperty(d, window, XInternAtom(d, "_NET_WM_USER_TIME", False), XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&never, 1);
    XCloseDisplay(d);   // (sends it)
}
#else
typedef int R36NoSimWindow;   // (an empty file is not C)
#endif
