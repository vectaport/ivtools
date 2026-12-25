/*
 * Copyright (c) 2026 Vectaport Inc.
 *
 * Permission to use, copy, modify, distribute, and sell this software and
 * its documentation for any purpose is hereby granted without fee, provided
 * that the above copyright notice appear in all copies and that both that
 * copyright notice and this permission notice appear in supporting
 * documentation, and that the names of the copyright holders not be used in
 * advertising or publicity pertaining to distribution of the software
 * without specific, written prior permission.  The copyright holders make
 * no representations about the suitability of this software for any purpose.
 * It is provided "as is" without express or implied warranty.
 *
 * THE COPYRIGHT HOLDERS DISCLAIM ALL WARRANTIES WITH REGARD TO THIS
 * SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.
 * IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY SPECIAL,
 * INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING
 * FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT,
 * NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION
 * WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*
 * The keysyms code above InterViews compares Event::keysym() against.
 * Values are X keysym numbers, the vocabulary every window-system backend
 * hands back (xkbcommon uses the same numbering), so this needs no X11
 * header.  Names and values match X11/keysymdef.h token for token, so a
 * translation unit that also includes that header sees identical
 * redefinitions rather than conflicts.
 */

#ifndef ivstd_keysyms_h
#define ivstd_keysyms_h

/* editing and control */
#define XK_BackSpace                     0xff08
#define XK_Tab                           0xff09
#define XK_Linefeed                      0xff0a
#define XK_Return                        0xff0d
#define XK_Escape                        0xff1b
#define XK_Delete                        0xffff
#define XK_Insert                        0xff63
#define XK_KP_Enter                      0xff8d

/* cursor motion */
#define XK_Home                          0xff50
#define XK_Left                          0xff51
#define XK_Up                            0xff52
#define XK_Right                         0xff53
#define XK_Down                          0xff54
#define XK_Prior                         0xff55
#define XK_Page_Up                       0xff55
#define XK_Next                          0xff56
#define XK_Page_Down                     0xff56
#define XK_End                           0xff57

/* function keys, with the Sun L/R aliases the text views bind */
#define XK_F1                            0xffbe
#define XK_F2                            0xffbf
#define XK_F3                            0xffc0
#define XK_F4                            0xffc1
#define XK_F5                            0xffc2
#define XK_F6                            0xffc3
#define XK_F7                            0xffc4
#define XK_F8                            0xffc5
#define XK_F9                            0xffc6
#define XK_F10                           0xffc7
#define XK_F11                           0xffc8
#define XK_F12                           0xffc9
#define XK_L6                            0xffcd
#define XK_L8                            0xffcf
#define XK_L9                            0xffd0
#define XK_L10                           0xffd1
#define XK_R7                            0xffd8
#define XK_R9                            0xffda
#define XK_R13                           0xffde
#define XK_R15                           0xffe0

/* modifiers: Shift_L and Hyper_R bound the contiguous modifier range */
#define XK_Shift_L                       0xffe1
#define XK_Shift_R                       0xffe2
#define XK_Control_L                     0xffe3
#define XK_Control_R                     0xffe4
#define XK_Caps_Lock                     0xffe5
#define XK_Shift_Lock                    0xffe6
#define XK_Meta_L                        0xffe7
#define XK_Meta_R                        0xffe8
#define XK_Alt_L                         0xffe9
#define XK_Alt_R                         0xffea
#define XK_Super_L                       0xffeb
#define XK_Super_R                       0xffec
#define XK_Hyper_L                       0xffed
#define XK_Hyper_R                       0xffee

/* Event::keymask() bits, as X11/X.h numbers them */
#define ShiftMask		(1<<0)
#define LockMask		(1<<1)
#define ControlMask		(1<<2)
#define Mod1Mask		(1<<3)
#define Mod2Mask		(1<<4)
#define Mod3Mask		(1<<5)
#define Mod4Mask		(1<<6)
#define Mod5Mask		(1<<7)

/* Latin-1 printables */
#define XK_space                         0x0020
#define XK_A                             0x0041
#define XK_Z                             0x005a
#define XK_a                             0x0061
#define XK_z                             0x007a

#endif /* ivstd_keysyms_h */
