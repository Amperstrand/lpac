#pragma once

struct applet_entry {
    const char *name;
    int (*main)(int argc, char **argv);
};

void applet_usage(const char *selfname, const struct applet_entry **entries);
int applet_entry(int argc, char **argv, const struct applet_entry **entries);
