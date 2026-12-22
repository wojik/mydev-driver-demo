#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/sched.h>

#define DEVICE_NAME "mydev"
#define CLASS_NAME  "mydev_class"
#define RING_SIZE   128

MODULE_LICENSE("GPL");
MODULE_AUTHOR("wojik");
MODULE_DESCRIPTION("Streaming Character Device (FIFO Ring Buffer) with transform modes and metrics");
MODULE_VERSION("2.1");

enum op_mode {
    MODE_NORMAL = 0,
    MODE_UPPER,
    MODE_ROT13,
    MODE_REVERSE
};

static int major_number;
static char ring_buf[RING_SIZE];
static size_t head = 0;
static size_t tail = 0;
static size_t data_count = 0;

static enum op_mode current_mode = MODE_NORMAL;
static unsigned long total_rx = 0;
static unsigned long total_tx = 0;
static unsigned long write_ops = 0;
static unsigned long read_ops = 0;
static pid_t last_pid = 0;

static struct class *mydev_class = NULL;
static struct device *mydev_device = NULL;

static DEFINE_MUTEX(mydev_mutex);

static int     dev_open(struct inode *, struct file *);
static int     dev_release(struct inode *, struct file *);
static ssize_t dev_read(struct file *, char __user *, size_t, loff_t *);
static ssize_t dev_write(struct file *, const char __user *, size_t, loff_t *);

static struct file_operations fops = {
    .owner   = THIS_MODULE,
    .open    = dev_open,
    .read    = dev_read,
    .write   = dev_write,
    .release = dev_release,
};

static char *mydev_devnode(const struct device *dev, umode_t *mode) {
    if (mode)
        *mode = 0666;
    return NULL;
}

static const char *mode_to_str(enum op_mode mode) {
    switch (mode) {
        case MODE_UPPER:   return "UPPERCASE";
        case MODE_ROT13:   return "ROT13";
        case MODE_REVERSE: return "REVERSE";
        default:           return "NORMAL";
    }
}

/* Pomocnicza funkcja wrzucajaca ciag znakow do bufora kolowego */
static size_t ring_push_bytes(const char *src, size_t len) {
    size_t pushed = 0;
    while (pushed < len && data_count < RING_SIZE) {
        ring_buf[head] = src[pushed];
        head = (head + 1) % RING_SIZE;
        data_count++;
        pushed++;
    }
    return pushed;
}

/* Transformacja pojedynczego znaku w locie (dla UPPER i ROT13) */
static char transform_char(char c, enum op_mode mode) {
    if (mode == MODE_UPPER) {
        if (c >= 'a' && c <= 'z')
            return c - ('a' - 'A');
    } else if (mode == MODE_ROT13) {
        if (c >= 'a' && c <= 'z')
            return 'a' + ((c - 'a' + 13) % 26);
        if (c >= 'A' && c <= 'Z')
            return 'A' + ((c - 'A' + 13) % 26);
    }
    return c;
}

static int __init mydev_init(void) {
    major_number = register_chrdev(0, DEVICE_NAME, &fops);
    if (major_number < 0)
        return major_number;

    mydev_class = class_create(CLASS_NAME);
    if (IS_ERR(mydev_class)) {
        unregister_chrdev(major_number, DEVICE_NAME);
        return PTR_ERR(mydev_class);
    }

    mydev_class->devnode = mydev_devnode;

    mydev_device = device_create(mydev_class, NULL, MKDEV(major_number, 0), NULL, DEVICE_NAME);
    if (IS_ERR(mydev_device)) {
        class_destroy(mydev_class);
        unregister_chrdev(major_number, DEVICE_NAME);
        return PTR_ERR(mydev_device);
    }

    mutex_init(&mydev_mutex);
    pr_info("mydev: Zaladowano strumieniowy sterownik (%d B) pod /dev/%s (Major: %d)\n",
            RING_SIZE, DEVICE_NAME, major_number);
    return 0;
}

static void __exit mydev_exit(void) {
    mutex_destroy(&mydev_mutex);
    device_destroy(mydev_class, MKDEV(major_number, 0));
    class_destroy(mydev_class);
    unregister_chrdev(major_number, DEVICE_NAME);
    pr_info("mydev: Wyrejestrowano /dev/%s\n", DEVICE_NAME);
}

static int dev_open(struct inode *inodep, struct file *filep) {
    pr_info("mydev: open() przez PID %d (%s)\n", current->pid, current->comm);
    return 0;
}

static ssize_t dev_read(struct file *filep, char __user *user_buffer, size_t len, loff_t *offset) {
    size_t bytes_read = 0;

    if (!mutex_trylock(&mydev_mutex))
        return -EBUSY;

    if (data_count == 0) {
        mutex_unlock(&mydev_mutex);
        return 0; /* EOF */
    }

    while (bytes_read < len && data_count > 0) {
        char ch = ring_buf[tail];
        if (copy_to_user(user_buffer + bytes_read, &ch, 1) != 0) {
            mutex_unlock(&mydev_mutex);
            return -EFAULT;
        }
        tail = (tail + 1) % RING_SIZE;
        data_count--;
        bytes_read++;
        total_tx++;
    }

    read_ops++;
    last_pid = current->pid;
    pr_info("mydev: read() zdjal %zu B (pozostalo: %zu/%d B, head=%zu, tail=%zu)\n",
            bytes_read, data_count, RING_SIZE, head, tail);

    mutex_unlock(&mydev_mutex);
    return bytes_read;
}

static ssize_t dev_write(struct file *filep, const char __user *user_buffer, size_t len, loff_t *offset) {
    char kbuf[RING_SIZE];
    size_t to_copy;
    size_t written = 0;

    if (!mutex_trylock(&mydev_mutex))
        return -EBUSY;

    to_copy = min(len, (size_t)(RING_SIZE - 1));
    memset(kbuf, 0, sizeof(kbuf));

    if (copy_from_user(kbuf, user_buffer, to_copy) != 0) {
        mutex_unlock(&mydev_mutex);
        return -EFAULT;
    }

    last_pid = current->pid;

    /* Obsluga komend sterujacych */
    if (strncmp(kbuf, "CMD:NORMAL", 10) == 0) {
        current_mode = MODE_NORMAL;
        pr_info("mydev: Tryb -> NORMAL\n");
        mutex_unlock(&mydev_mutex);
        return len;
    } else if (strncmp(kbuf, "CMD:UPPER", 9) == 0) {
        current_mode = MODE_UPPER;
        pr_info("mydev: Tryb -> UPPERCASE\n");
        mutex_unlock(&mydev_mutex);
        return len;
    } else if (strncmp(kbuf, "CMD:ROT13", 9) == 0) {
        current_mode = MODE_ROT13;
        pr_info("mydev: Tryb -> ROT13\n");
        mutex_unlock(&mydev_mutex);
        return len;
    } else if (strncmp(kbuf, "CMD:REVERSE", 11) == 0) {
        current_mode = MODE_REVERSE;
        pr_info("mydev: Tryb -> REVERSE\n");
        mutex_unlock(&mydev_mutex);
        return len;
    } else if (strncmp(kbuf, "CMD:CLEAR", 9) == 0) {
        head = tail = data_count = 0;
        pr_info("mydev: Bufor wyczyszczony\n");
        mutex_unlock(&mydev_mutex);
        return len;
    } else if (strncmp(kbuf, "CMD:STATS", 9) == 0) {
        char stats[RING_SIZE];
        int stats_len;
        head = tail = data_count = 0;
        stats_len = scnprintf(stats, sizeof(stats),
            "[STATS] Mode:%s | Buf:%zu/%dB | RX:%luB TX:%luB | Ops(W/R):%lu/%lu | PID:%d\n",
            mode_to_str(current_mode), data_count, RING_SIZE,
            total_rx, total_tx, write_ops, read_ops, last_pid);
        ring_push_bytes(stats, stats_len);
        pr_info("mydev: Wygenerowano telemetrie do strumienia\n");
        mutex_unlock(&mydev_mutex);
        return len;
    }

    /* Sprawdzenie zapelnienia bufora kolowego */
    if (data_count == RING_SIZE) {
        pr_warn("mydev: Bufor pelny (%d/%d B) -> zwracam -ENOSPC\n", RING_SIZE, RING_SIZE);
        mutex_unlock(&mydev_mutex);
        return -ENOSPC;
    }

    /* Tryb REVERSE odwraca zapisywany fragment (z zachowaniem '\n' na koncu) */
    if (current_mode == MODE_REVERSE) {
        size_t eff_len = to_copy;
        size_t i;
        if (eff_len > 0 && kbuf[eff_len - 1] == '\n')
            eff_len--;
        for (i = 0; i < eff_len / 2; i++) {
            char tmp = kbuf[i];
            kbuf[i] = kbuf[eff_len - 1 - i];
            kbuf[eff_len - 1 - i] = tmp;
        }
    }

    /* Dopisywanie bajtow do bufora kolowego z transformacja w locie */
    while (written < to_copy && data_count < RING_SIZE) {
        char ch = transform_char(kbuf[written], current_mode);
        ring_buf[head] = ch;
        head = (head + 1) % RING_SIZE;
        data_count++;
        written++;
        total_rx++;
    }

    write_ops++;
    pr_info("mydev: write() dopisal %zu B [tryb: %s] (zajete: %zu/%d B, head=%zu, tail=%zu)\n",
            written, mode_to_str(current_mode), data_count, RING_SIZE, head, tail);

    mutex_unlock(&mydev_mutex);
    return written;
}

static int dev_release(struct inode *inodep, struct file *filep) {
    pr_info("mydev: release() zamknieto deskryptor (PID %d)\n", current->pid);
    return 0;
}

module_init(mydev_init);
module_exit(mydev_exit);
