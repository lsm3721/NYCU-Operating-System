/*
 * kfetch_mod_314581019.c: System Information Fetching Kernel Module
 * Assignment 3 for NYCU OS
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/utsname.h>
#include <linux/sysinfo.h>
#include <linux/sched/signal.h>
#include <linux/time.h>
#include <linux/ktime.h>
#include <linux/of.h>
#include <linux/mm.h>
#include <linux/cpu.h>
#include <linux/slab.h>

#define DEVICE_NAME "kfetch"
#define KFETCH_NUM_INFO 6

// 定義資訊遮罩的位元 (需與 kfetch.h 一致)
#define KFETCH_RELEASE   (1 << 0)
#define KFETCH_NUM_CPUS  (1 << 1)
#define KFETCH_CPU_MODEL (1 << 2)
#define KFETCH_MEM       (1 << 3)
#define KFETCH_UPTIME    (1 << 4)
#define KFETCH_NUM_PROCS (1 << 5)
#define KFETCH_FULL_INFO ((1 << KFETCH_NUM_INFO) - 1)

// 定義 Logo 圖案
#define LOGO_LINES 7
#define LOGO_WIDTH_FIELD 22 // 設定 Logo 欄位的總寬度，用於對齊資訊

static const char *logo[] = {
    "        .-.        ", // 每個字串前面都增加了空白來達成對齊效果
    "       (.. |       ",
    "       <>  |       ",
    "      / --- \\      ",
    "     ( |   | )     ",
    "   |\\\\_)__(_//|   ",
    "  <__)------(__>   "
};


// ANSI 顏色碼
#define COLOR_RESET "\033[0m"
#define COLOR_BLUE  "\033[0;34m" // 藍色
#define COLOR_CYAN  "\033[0;36m" // 青色 (給 Logo)
#define COLOR_GREEN "\033[0;32m" // 綠色 (給資訊標籤)
#define COLOR_WHITE "\033[0;37m" // 白色 (給資訊內容)


MODULE_LICENSE("GPL");
MODULE_AUTHOR("314581019 Li Shao-Min");
MODULE_DESCRIPTION("System Information Fetching Kernel Module");

// 全域變數
static int major; // 裝置的主編號
static struct class *kfetch_class = NULL;
static struct device *kfetch_device = NULL;
static struct cdev kfetch_cdev;
static int mask_info = KFETCH_FULL_INFO; // 預設顯示所有資訊
static DEFINE_MUTEX(kfetch_mutex); // 宣告 Mutex 鎖，用於保護共享資料 (mask_info) 和讀取過程

// Open 函式：開啟裝置
static int kfetch_open(struct inode *inode, struct file *file) {
    return 0;
}

// Release 函式：關閉裝置
static int kfetch_release(struct inode *inode, struct file *file) {
    return 0;
}

// Write 函式：設定資訊遮罩
static ssize_t kfetch_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos) {
    int new_mask;

    // 確保寫入的大小是 int
    if (count != sizeof(int)) 
        return -EINVAL;

    // 從使用者空間複製資料
    if (copy_from_user(&new_mask, buf, sizeof(int))) 
        return -EFAULT;

    // 使用 Mutex 保護寫入操作，確保執行緒安全
    mutex_lock(&kfetch_mutex);
    mask_info = new_mask;
    mutex_unlock(&kfetch_mutex);

    return count;
}

// Read 函式：讀取並格式化系統資訊
static ssize_t kfetch_read(struct file *file, char __user *buf, size_t count, loff_t *ppos) {
    char *kbuf; // 用於暫存輸出的緩衝區
    int len = 0;
    int mask;
    
    // 資訊變數
    struct new_utsname *uts;
    struct sysinfo si;
    struct task_struct *task;
    struct device_node *np;
    const char *cpu_isa = "Unknown";
    unsigned long free_mem_mb, total_mem_mb;
    int num_procs = 0;
    s64 uptime_ns;
    long uptime_min;
    int i;
    
    // 儲存資訊字串的陣列 (Hostname + Separator + 6 others)
    char *info_lines[8]; 
    int info_count = 0;
    for (i = 0; i < 8; i++) info_lines[i] = NULL;

    // 簡單的 EOF 處理：如果 offset > 0，表示已經讀過了，回傳 0
    if (*ppos > 0) return 0;

    // 分配核心記憶體給緩衝區 (4KB 足夠容納輸出)
    kbuf = kmalloc(4096, GFP_KERNEL);
    if (!kbuf) return -ENOMEM;

    // 鎖定 Mutex，確保在讀取和生成資料的過程中 mask 不會被改變，且避免並發讀取問題
    mutex_lock(&kfetch_mutex);
    mask = mask_info;

    // 1. 獲取 Hostname (強制顯示)
    uts = utsname();
    info_lines[info_count] = kmalloc(128, GFP_KERNEL);
    snprintf(info_lines[info_count++], 128, "%s", uts->nodename);

    // 2. 分隔線 (長度等於 Hostname)
    info_lines[info_count] = kmalloc(128, GFP_KERNEL);
    {
        int hlen = strlen(uts->nodename);
        int j;
        for(j=0; j<hlen; j++) info_lines[info_count][j] = '-';
        info_lines[info_count][hlen] = '\0';
        info_count++;
    }

    // 3. Kernel Release
    if (mask & KFETCH_RELEASE) {
        info_lines[info_count] = kmalloc(128, GFP_KERNEL);
        snprintf(info_lines[info_count++], 128, COLOR_GREEN "Kernel: " COLOR_WHITE " %s", uts->release);
    }

    // 4. CPU Model (讀取 Device Tree)
    if (mask & KFETCH_CPU_MODEL) {
        // 嘗試讀取 /cpus/cpu@0 的 riscv,isa 屬性
        np = of_find_node_by_path("/cpus/cpu@0");
        if (!np) np = of_get_cpu_node(0, NULL); // fallback
        
        if (np) {
            if (of_property_read_string(np, "riscv,isa", &cpu_isa) < 0) {
                 cpu_isa = "Unknown";
            }
            of_node_put(np); // 釋放節點
        }
        info_lines[info_count] = kmalloc(256, GFP_KERNEL); // 增加緩衝區大小以應對長的 ISA 字串
        snprintf(info_lines[info_count++], 256, COLOR_GREEN "CPU:    " COLOR_WHITE " %s", cpu_isa);
    }

    // 5. CPUs (Online / Total)
    if (mask & KFETCH_NUM_CPUS) {
        info_lines[info_count] = kmalloc(128, GFP_KERNEL);
        snprintf(info_lines[info_count++], 128, COLOR_GREEN "CPUs:   " COLOR_WHITE " %d / %d", num_online_cpus(), num_possible_cpus());
    }

    // 6. Memory (MB)
    if (mask & KFETCH_MEM) {
        si_meminfo(&si);
        // 單位轉換：pages * mem_unit / 1024 / 1024 = MB
        // 先轉成 bytes 再除以 1MB (1 << 20)
        free_mem_mb = (si.freeram * si.mem_unit) >> 20;
        total_mem_mb = (si.totalram * si.mem_unit) >> 20;
        info_lines[info_count] = kmalloc(128, GFP_KERNEL);
        snprintf(info_lines[info_count++], 128, COLOR_GREEN "Mem:    " COLOR_WHITE " %lu MB / %lu MB", free_mem_mb, total_mem_mb);
    }

    // 7. Procs (Process count)
    if (mask & KFETCH_NUM_PROCS) {
        // 遍歷所有行程計算數量
        for_each_process(task) {
            num_procs++;
        }
        info_lines[info_count] = kmalloc(128, GFP_KERNEL);
        snprintf(info_lines[info_count++], 128, COLOR_GREEN "Procs:  " COLOR_WHITE " %d", num_procs);
    }

    // 8. Uptime (Minutes)
    if (mask & KFETCH_UPTIME) {
        uptime_ns = ktime_get_boottime_ns();
        uptime_min = uptime_ns / 60000000000; // ns -> min
        info_lines[info_count] = kmalloc(128, GFP_KERNEL);
        snprintf(info_lines[info_count++], 128, COLOR_GREEN "Uptime: " COLOR_WHITE " %ld mins", uptime_min);
    }

    // --- 組合輸出 ---
    // Logo 有 7 行，資訊行數不固定，取最大值進行迴圈
    int max_lines = (LOGO_LINES > info_count) ? LOGO_LINES : info_count;
    char *ptr = kbuf;

    for (i = 0; i < max_lines; i++) {
        // 1. 輸出 Logo 部分 (加上顏色，並確保對齊)
        if (i < LOGO_LINES) {
            // (1). 印出顏色與 Logo
            ptr += sprintf(ptr, "%s%s", COLOR_CYAN, logo[i]);
            
            // (2). 計算需要補多少空白 (修改處：只計算 Logo 實際長度，不扣顏色碼長度)
            int padding = LOGO_WIDTH_FIELD - strlen(logo[i]);
            if (padding < 1) padding = 1; // 至少保留一格空隙
            
            // (3). 印出空白並重設顏色
            ptr += sprintf(ptr, "%*s%s", padding, "", COLOR_RESET);

        } else {
            // 如果 Logo 印完了，補空白
            ptr += sprintf(ptr, "%-*s", LOGO_WIDTH_FIELD, ""); 
        }

        // 2. 輸出資訊部分
        if (i < info_count) {
            ptr += sprintf(ptr, "%s%s", info_lines[i], COLOR_RESET); // 資訊結束後重設顏色
            kfree(info_lines[i]); // 用完釋放字串記憶體
        }
        
        // 3. 換行
        ptr += sprintf(ptr, "\n");
    }
    *ptr = '\0'; // 結尾

    len = ptr - kbuf; // 計算總長度
    mutex_unlock(&kfetch_mutex); // 解鎖

    // 複製到使用者空間
    if (len > count) len = count; 
    if (copy_to_user(buf, kbuf, len)) {
        kfree(kbuf);
        return -EFAULT;
    }

    kfree(kbuf); // 釋放暫存緩衝區
    *ppos += len;
    return len;
}

// File Operations 結構
static const struct file_operations kfetch_ops = {
    .owner = THIS_MODULE,
    .read = kfetch_read,
    .write = kfetch_write,
    .open = kfetch_open,
    .release = kfetch_release,
};

// 模組初始化
static int __init kfetch_init(void) {
    int ret;
    dev_t dev;

    // 1. 動態配置 Device Number
    ret = alloc_chrdev_region(&dev, 0, 1, DEVICE_NAME);
    if (ret < 0) {
        pr_err("kfetch: Failed to allocate char dev region\n");
        return ret;
    }
    major = MAJOR(dev);

    // 2. 初始化 cdev
    cdev_init(&kfetch_cdev, &kfetch_ops);
    kfetch_cdev.owner = THIS_MODULE;

    // 3. 新增 cdev 到系統
    ret = cdev_add(&kfetch_cdev, dev, 1);
    if (ret < 0) {
        unregister_chrdev_region(dev, 1);
        pr_err("kfetch: Failed to add cdev\n");
        return ret;
    }

    // 4. 建立 Class (/sys/class/kfetch)
    kfetch_class = class_create(DEVICE_NAME);
    if (IS_ERR(kfetch_class)) {
        cdev_del(&kfetch_cdev);
        unregister_chrdev_region(dev, 1);
        pr_err("kfetch: Failed to create class\n");
        return PTR_ERR(kfetch_class);
    }

    // 5. 建立 Device Node (/dev/kfetch)
    kfetch_device = device_create(kfetch_class, NULL, dev, NULL, DEVICE_NAME);
    if (IS_ERR(kfetch_device)) {
        class_destroy(kfetch_class);
        cdev_del(&kfetch_cdev);
        unregister_chrdev_region(dev, 1);
        pr_err("kfetch: Failed to create device\n");
        return PTR_ERR(kfetch_device);
    }

    pr_info("kfetch: Module loaded, device /dev/%s created\n", DEVICE_NAME);
    return 0;
}

// 模組卸載
static void __exit kfetch_exit(void) {
    device_destroy(kfetch_class, MKDEV(major, 0));
    class_destroy(kfetch_class);
    cdev_del(&kfetch_cdev);
    unregister_chrdev_region(MKDEV(major, 0), 1);
    pr_info("kfetch: Module unloaded\n");
}

module_init(kfetch_init);
module_exit(kfetch_exit);