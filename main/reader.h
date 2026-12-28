#pragma once
#include "rc522_picc.h"

struct Card {
    char uid[RC522_PICC_UID_STR_BUFFER_SIZE_MAX];
};
void startReader();
bool takeCard(Card& card);
