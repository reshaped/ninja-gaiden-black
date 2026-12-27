// the place of a title choice among those on offer

#include "menu/choice.h"
#include "save/system_save.h"

int choice_offered_index(int n)
{
    int count = 0;
    if (n < MENU_CHOICES) {
        ChoiceOffer *choices = menu_choices;
        for (int i = 0; i < MENU_CHOICES; i++) {
            int offered = 0;
            switch (choices[i].kind) {
            case CHOICE_ALWAYS:
                offered = 1;
                break;
            case CHOICE_VIEWER_UNLOCKED:
                if (system_save.viewer_unlocked) {
                    offered = 1;
                }
                break;
            case CHOICE_CODE_GAME_UNLOCKED:
                if (system_save.title_launch_unlocked ||
                    system_save.code_game_1_unlocked ||
                    system_save.code_game_2_offered) {
                    offered = 1;
                }
                break;
            }
            if (i == n) {
                if (!offered) {
                    count = 0;
                }
                break;
            }
            if (offered) {
                count++;
            }
        }
    }
    return count;
}
