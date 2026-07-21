#include "mp3_test.h"

#include <stdio.h>

#include "background_task.h"
#include "test_cmd.h"

static void Mp3TestFunc(int argc, char *argv[]);

void Mp3TestInit(void)
{
    RegisterTestCmd("mp3:", Mp3TestFunc);
}

static void Mp3TestFunc(int argc, char *argv[])
{
    bool sent;

    if (argc != 1) {
        printf("usage: #mp3: <file path>\n");
        return;
    }

    sent = SendBackgroundMp3Play(argv[0]);
    if (!sent) {
        printf("mp3 message send failed\n");
    }
}
