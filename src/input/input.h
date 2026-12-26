#ifndef INPUT_H
#define INPUT_H

/* State for the synthetic D/F keyboard created through Linux uinput. */
typedef struct {
    int fd;
    int keys[2]; // [0] = primary key (KEY_D), [1] = secondary key (KEY_F)
} VirtualKeyboard;

// Creates a virtual uinput keyboard with KEY_D and KEY_F enabled.
// Returns 0 on success, -1 on failure.
int vkbd_init(VirtualKeyboard *vkbd);

// Sends a key press (1) or release (0) for key_index (0 = D, 1 = F).
void vkbd_send_key(VirtualKeyboard *vkbd, int key_index, int is_pressed);

// Releases keys and destroys the virtual uinput device.
void vkbd_destroy(VirtualKeyboard *vkbd);

#endif

