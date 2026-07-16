#include <iostream>
#include <fstream>
#include <unistd.h>
#include <linux/fb.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <string.h>
#include <stdio.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <linux/kd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/mman.h>
#include <termios.h>
#include <sys/random.h>
#include <stdexcept>
#include <vector>
#include <thread>
#include <chrono>


int load_module(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror("open module");
        return -1;
    }

    int ret = syscall(SYS_finit_module, fd, "", 0);

    close(fd);

    if (ret < 0) {
        fprintf(stderr, "finit_module failed: errno=%d (%s)\n",
                errno, strerror(errno));
        system("dmesg | tail -30");
        return -1;
    }

    return 0;
}


bool is_qemu()
{
    std::ifstream f("/sys/class/dmi/id/sys_vendor");
    std::string s;

    if (f >> s)
        return s == "QEMU";

    return false;
}

void load_gpu_driver()
{
    if (is_qemu()) {
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/gpu/drm/bochs/bochs.ko");
    }
    else {
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/gpu/drm/drm_buddy.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/gpu/drm/ttm/ttm.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/media/cec/core/cec.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/gpu/drm/display/drm_display_helper.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/char/agp/intel-gtt.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/i2c/algos/i2c-algo-bit.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/platform/wmi/wmi.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/acpi/video.ko");
        load_module("/lib/modules/7.1.3-arch1-1/kernel/drivers/gpu/drm/i915/i915.ko");
    }
}


void get_random_bytes(void* buffer, size_t len)
{
    uint8_t* p = static_cast<uint8_t*>(buffer);

    while (len > 0) {
        ssize_t n = getrandom(p, len, 0);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            throw std::runtime_error("getrandom failed");
        }

        p += n;
        len -= n;
    }
}


int main() {
    std::cout << "test" << std::endl;

    if (mount("devtmpfs", "/dev", "devtmpfs", 0, nullptr) != 0)
    perror("devtmpfs");

    if (mount("proc", "/proc", "proc", 0, nullptr) != 0)
        perror("proc");

    if (mount("sysfs", "/sys", "sysfs", 0, nullptr) != 0)
        perror("sysfs");

    perror("proc");
    perror("sys");
    perror("dev");

    

    std::cout << "loading module" << std::endl;

    load_gpu_driver();

    std::cout << "module done" << std::endl;

    sleep(2);


    std::cout << "disabling cursor" << std::endl;

    int tty = open("/dev/tty0", O_RDWR | O_NONBLOCK);
    write(tty, "\033[?25l", 6);   // hide cursor
    struct termios oldt, newt;
    tcgetattr(tty, &oldt);
    newt = oldt;
    newt.c_lflag &= ~(ECHO);      // don't display typed characters
    newt.c_lflag &= ~(ICANON);    // immediate input instead of line buffering
    tcsetattr(tty, TCSANOW, &newt);

    std::cout << "cursor disabled" << std::endl;


    int fbfd = open("/dev/fb0", O_RDWR);
    std::cout << fbfd << std::endl;
    
    if (fbfd == -1) {
        printf("open failed: %s\n", strerror(errno));
    }
    if (fbfd >= 0) {
        struct fb_var_screeninfo vinfo;
        struct fb_fix_screeninfo finfo;

        ioctl (fbfd, FBIOGET_VSCREENINFO, &vinfo);
        ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo);

        int fb_width = vinfo.xres;
        int fb_height = vinfo.yres;
        int fb_bpp = vinfo.bits_per_pixel;
        int fb_bytes = fb_bpp / 8;

        int fb_stride = finfo.line_length;

        std::cout << fb_width << std::endl << fb_height << std::endl << fb_bpp << std::endl;
        std::cout << "stride: " << fb_stride << std::endl;
        
        printf("red:   offset=%d length=%d\n", vinfo.red.offset, vinfo.red.length);
        printf("green: offset=%d length=%d\n", vinfo.green.offset, vinfo.green.length);
        printf("blue:  offset=%d length=%d\n", vinfo.blue.offset, vinfo.blue.length);

        sleep(1);

        int fb_data_size = fb_stride * fb_height;

        void *fbdata = mmap(nullptr, fb_data_size, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, (off_t)0);

        uint8_t* framebuffer = static_cast<uint8_t*>(fbdata);

        memset (fbdata, 0, fb_data_size);

        int cell_size = 4;

        size_t rows = fb_height / cell_size;
        size_t cols = fb_width / cell_size;

        std::vector<std::vector<int>> cells(rows, std::vector<int>(cols, 0));
        std::vector<std::vector<int>> next_cells(rows, std::vector<int>(cols, 0));

        size_t total_bits = rows * cols;
        size_t total_bytes = (total_bits + 7) / 8;

        std::vector<uint8_t> random(total_bytes);

        getrandom(random.data(), random.size(), 0);

        size_t bit = 0;
        for (size_t y = 0; y < rows; ++y) {
            for (size_t x = 0; x < cols; ++x, ++bit) {
                cells[y][x] = (random[bit / 8] >> (bit % 8)) & 1;
            }
        }


        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {

                int color = cells[y][x] ? 180 : 0;

                for (int py = 0; py < cell_size; py++) {
                    uint8_t* row =
                        framebuffer +
                        (y * cell_size + py) * fb_stride +
                        x * cell_size * fb_bytes;


                
                    for (int px = 0; px < cell_size; px++) {
                        row[px * fb_bytes + 0] = color;
                        row[px * fb_bytes + 1] = color;
                        row[px * fb_bytes + 2] = color;
                    }
                }
            }
        }

        while (1) {
            auto time_start = std::chrono::high_resolution_clock::now();
            bool reset = false;
            char c;
            if (read(tty, &c, 1) == 1) {
                switch(c) {
                    case ' ':
                        getrandom(random.data(), random.size(), 0);

                        size_t bit = 0;
                        for (size_t y = 0; y < rows; ++y) {
                            for (size_t x = 0; x < cols; ++x, ++bit) {
                                cells[y][x] = (random[bit / 8] >> (bit % 8)) & 1;
                            }
                        }

                        reset = true;
                        
                        break;
                }
            }

            for (auto& row : next_cells) {
                std::fill(row.begin(), row.end(), 0);
            }

            // auto start = std::chrono::high_resolution_clock::now();
            for (int i = 0; i < rows; i++) {
                for (int j = 0; j < cols; j++) {
                    int up = (i == 0) ? rows-1 : i-1;
                    int down = (i+1 == rows) ? 0 : i+1;

                    int left = (j == 0) ? cols-1 : j-1;
                    int right = (j+1 == cols) ? 0 : j+1;
                    int neighbors_count = cells[up][left]
                                        + cells[up][j]
                                        + cells[up][right]
                                        + cells[i][left]
                                        + cells[i][right]
                                        + cells[down][left]
                                        + cells[down][j]
                                        + cells[down][right];

                    if (cells[i][j]) {
                        next_cells[i][j] = (neighbors_count == 2 || neighbors_count == 3);
                    } else {
                        next_cells[i][j] = (neighbors_count == 3);
                    }
                }
            }
            // auto end = std::chrono::high_resolution_clock::now();
            // auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
            // std::cout << "math: " << duration.count() << " ms\n";

            std::swap(cells, next_cells);


            // start = std::chrono::high_resolution_clock::now();
            for (int y = 0; y < rows; y++) {
                for (int x = 0; x < cols; x++) {
                    if (cells[y][x] == next_cells[y][x] && !reset) {
                        continue;
                    }

                    int color = cells[y][x] ? 180 : 0;

                    for (int py = 0; py < cell_size; py++) {
                        uint8_t* row =
                            framebuffer +
                            (y * cell_size + py) * fb_stride +
                            x * cell_size * fb_bytes;

                        for (int px = 0; px < cell_size; px++) {
                            row[px * fb_bytes + 0] = color;
                            row[px * fb_bytes + 1] = color;
                            row[px * fb_bytes + 2] = color;
                        }
                    }
                }
            }
            // end = std::chrono::high_resolution_clock::now();
            // duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
            // std::cout << "drawing: " << duration.count() << " ms\n";

            auto time_end = std::chrono::high_resolution_clock::now();
            auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(time_end - time_start);

            if (duration.count() < 50) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50 - duration.count()));
            }
        }

        munmap (fbdata, fb_data_size);
        close (fbfd);
    }

    tcsetattr(tty, TCSANOW, &oldt);
    close(tty);

    return 0;
}