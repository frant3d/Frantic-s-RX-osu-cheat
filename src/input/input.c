/* Virtual uinput keyboard implementation: creates one synthetic D/F keyboard. */
#include "input.h"
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Write one Linux input_event and an optional SYN_REPORT is emitted separately. */
static void emit_event(int fd, int type, int code, int val) {
    struct input_event ie;
    memset(&ie, 0, sizeof(ie));
    ie.type = type;
    ie.code = code;
    ie.value = val;
    write(fd, &ie, sizeof(ie));
}

/* Open, configure, create, and briefly wait for the virtual uinput device. */
int vkbd_init(VirtualKeyboard *vkbd) {
    if (!vkbd) return -1;

    vkbd->keys[0] = KEY_D;
    vkbd->keys[1] = KEY_F;
    vkbd->fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (vkbd->fd < 0) {
        perror("open /dev/uinput");
        return -1;
    }

    ioctl(vkbd->fd, UI_SET_EVBIT, EV_KEY);
    ioctl(vkbd->fd, UI_SET_KEYBIT, KEY_D);
    ioctl(vkbd->fd, UI_SET_KEYBIT, KEY_F);

    struct uinput_setup usetup;
    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor = 0x1234;
    usetup.id.product = 0x5678;
    snprintf(usetup.name, sizeof(usetup.name), "osu-virtual-kb");

    if (ioctl(vkbd->fd, UI_DEV_SETUP, &usetup) < 0) {
        perror("UI_DEV_SETUP");
        close(vkbd->fd);
        return -1;
    }

    if (ioctl(vkbd->fd, UI_DEV_CREATE) < 0) {
        perror("UI_DEV_CREATE");
        close(vkbd->fd);
        return -1;
    }

    // Give the compositor/kernel time to register the new virtual device. 150ms to register the new input device
    usleep(150000);
    return 0;
}

/* Send EV_KEY for D or F followed by EV_SYN to report the complete event. */
void vkbd_send_key(VirtualKeyboard *vkbd, int key_index, int is_pressed) {
    if (!vkbd || vkbd->fd < 0 || key_index < 0 || key_index > 1) return;

    emit_event(vkbd->fd, EV_KEY, vkbd->keys[key_index], is_pressed ? 1 : 0);
    emit_event(vkbd->fd, EV_SYN, SYN_REPORT, 0);
}

/* Safely release all synthetic keys and remove the uinput device. */
void vkbd_destroy(VirtualKeyboard *vkbd) {
    if (!vkbd || vkbd->fd < 0) return;

    // Ensure both keys are released before closing
    vkbd_send_key(vkbd, 0, 0);
    vkbd_send_key(vkbd, 1, 0);

    ioctl(vkbd->fd, UI_DEV_DESTROY);
    close(vkbd->fd);
    vkbd->fd = -1;
}

