#include <Arduino.h>
#include <float.h>
#include <malloc.h>

// Core tests that need a board: flash it, open the serial port, send any
// character. CI only builds it. Each check prints PASS or FAIL. If the output
// stops, the next check crashed; the ones that crashed before they were fixed
// also print their name first.

static int failed;

static void result(const char *name, bool ok) {
    if (!ok)
        failed++;
    Serial.print(ok ? "PASS " : "FAIL ");
    Serial.println(name);
    Serial.flush();
}

static void announce(const char *name) {
    Serial.print("...  ");
    Serial.println(name);
    Serial.flush();
}

//--------------------------------------------------------------------+
// libc from two tasks. "low" works without a pause, like loop(); "high"
// interrupts it on every tick, like the BLE task.
//--------------------------------------------------------------------+
static volatile bool run;
static volatile uint32_t wrong, finished;

static void floatTask(void *arg) {
    bool high = arg;
    char buf[40];
    while (run) {
        if (high)
            vTaskDelay(1);
        snprintf(buf, sizeof(buf), high ? "%.3f" : "%.5f", high ? 123456.789 : 3.14159);
        if (strcmp(buf, high ? "123456.789" : "3.14159"))
            wrong++;
    }
    finished++;
    vTaskDelete(NULL);
}

static void heapTask(void *arg) {
    bool high = arg;
    uint8_t pattern = high ? 0x5A : 0xA5;
    uint32_t seed = high;
    while (run) {
        if (high)
            vTaskDelay(1);
        uint8_t *block = NULL;
        size_t size = 0;
        for (int i = 0; i < (high ? 3 : 12); i++) {
            seed = seed * 1103515245 + 12345;
            size_t wanted = size + 8 + (seed >> 16) % 64;
            uint8_t *moved = (uint8_t *)realloc(block, wanted);
            if (!moved)
                break;
            block = moved;
            for (size_t k = 0; k < size; k++) {
                if (block[k] != pattern) {
                    wrong++;
                    break;
                }
            }
            memset(block, pattern, wanted);
            size = wanted;
        }
        free(block);
    }
    finished++;
    vTaskDelete(NULL);
}

static void race(const char *name, TaskFunction_t task) {
    announce(name);
    wrong = finished = 0;
    run = true;
    vTaskPrioritySet(NULL, TASK_PRIO_HIGHEST);
    xTaskCreate(task, "low", 1024, NULL, TASK_PRIO_LOW, NULL);
    xTaskCreate(task, "high", 1024, (void *)1, TASK_PRIO_HIGH, NULL);
    delay(8000);
    run = false;
    for (int i = 0; i < 100 && finished < 2; i++)
        delay(10);
    vTaskPrioritySet(NULL, TASK_PRIO_LOW);
    result(name, finished == 2 && wrong == 0);
}

static volatile long otherRandom;

static void randomTask(void *) {
    otherRandom = random(1000000);
    finished++;
    vTaskDelete(NULL);
}

// randomSeed() has to apply to every task
static void testRandom() {
    randomSeed(1234);
    long expected = random(1000000);
    randomSeed(1234);
    finished = 0;
    xTaskCreate(randomTask, "random", 256, NULL, TASK_PRIO_HIGH, NULL);
    while (!finished)
        delay(1);
    result("randomSeed() applies to all tasks", otherRandom == expected);
}

static void shortTask(void *) {
    char buf[40];
    snprintf(buf, sizeof(buf), "%.2f", 12345.125); // needs a power of 5 that libc caches per task
    vTaskDelete(NULL);
}

static size_t heapAfterTasks(int count) {
    for (int i = 0; i < count; i++) {
        xTaskCreate(shortTask, "short", 512, NULL, TASK_PRIO_HIGH, NULL);
        delay(5); // the idle task frees the deleted one
    }
    return mallinfo().uordblks;
}

// Needs a platform newer than v0.5.0, which passes the headers of libc_nano to the compiler
static void testDeletedTasks() {
    size_t before = heapAfterTasks(2);
    result("deleted tasks free their libc buffers", heapAfterTasks(20) == before);
}

static void testHeapLimit() {
    size_t size = 1024 * 1024;
    void *block = malloc(size);
    result("malloc() fails beyond the end of RAM", block == NULL);
    free(block);
}

//--------------------------------------------------------------------+
// Print
//--------------------------------------------------------------------+
struct Sink : Print {
    size_t size;
    char text[8];
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t *buffer, size_t n) override {
        size = n;
        memset(text, 0, sizeof(text));
        memcpy(text, buffer, min(n, sizeof(text) - 1));
        return n;
    }
};

static void testPrint() {
    Sink sink;
    sink.print(3.14);
    result("print(float)", sink.size == 4 && !strcmp(sink.text, "3.14"));
    size_t n = sink.printf("%300d", 7);
    result("printf() cuts long text", sink.size == 255 && n == 255);
    sink.print(DBL_MAX);
    result("print() cuts long numbers", sink.size == 255);
}

//--------------------------------------------------------------------+
// String
//--------------------------------------------------------------------+
static __attribute__((noinline)) String make(const char *text) {
    return String(text);
}

static void testString() {
    {
        announce("String from an invalid String");
        String s;
        s = make(NULL);
        result("String from an invalid String", !s);
    }
    {
        String s("aaa");
        s.replace("aa", "aaa");
        result("replace() with a longer match", s == "aaaa");
    }
    {
        String s("xxxa");
        s.replace("a", s);
        result("replace() with itself", s == "xxxxxxa");
    }
    {
        // "bc" is still in the buffer, behind the end of the String
        String s("xabc");
        s.remove(1);
        result("startsWith() with a longer String", !s.startsWith("bc", 2));
    }
    {
        announce("String(-FLT_MAX, 8)");
        String s(-FLT_MAX, 8);
        result("String(-FLT_MAX, 8)", s == "-340282346638528859811704183484516925440.00000000");
    }
    {
        announce("String += 1e30f");
        String s("v=");
        s += 1e30f;
        result("String += 1e30f", s == "v=1000000015047466219876688855040.00");
    }
    {
        String s(23.456f);
        s += ' ';
        s += 1.5;
        result("String with small floats", s == "23.46 1.50");
    }
    {
        announce("s += s");
        bool ok = true;
        for (int length = 1; length < 40; length++) {
            for (int room = 0; room < 2; room++) {
                String s, expected;
                if (room)
                    s.reserve(100);
                for (int i = 0; i < length; i++)
                    s += (char)('a' + i % 26);
                for (int i = 0; i < 2 * length; i++)
                    expected += (char)('a' + i % length % 26);
                s += s;
                ok = ok && s == expected && s.length() == (unsigned)(2 * length);
            }
        }
        result("s += s", ok);
    }
    {
        String s("hello world");
        s.reserve(30);
        s += s.c_str() + 6;
        result("s += part of s", s == "hello worldworld");
    }
}

void setup() {
    Serial.begin(115200);
}

void loop() {
    if (!Serial.available()) {
        delay(10);
        return;
    }
    while (Serial.available())
        Serial.read();

    failed = 0;
    testPrint();
    testString();
    testRandom();
    testHeapLimit();
    testDeletedTasks();
    race("realloc() from two tasks", heapTask);
    race("%f from two tasks", floatTask);
    Serial.println(failed ? "DONE, FAILED" : "DONE, ALL PASSED");
}
