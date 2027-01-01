/* Every correction of dc_misprints.h is applied in its language, and no text is
 * left out of the memory of its table. */
#include "dc_labels.h"
#include "dc_misprints.h"
#include "ps2_ui.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    const unsigned count = sizeof dc_misprints / sizeof *dc_misprints;
    int problems = 0;
    if(argc != 3 || ps2_ui_load(argv[1]) < 0)
        return 2;
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        if(ps2_ui_select_language(argv[2], language) < 0)
            return 2;
        for(unsigned i = 0; i < count; ++i) {
            const char *text = ps2_ui_string(dc_misprints[i].id);
            if(dc_misprints[i].language != language ||
               dc_label_text(dc_misprints[i].id, language) != NULL)
                continue;
            if(strstr(text, dc_misprints[i].to) == NULL) {
                fprintf(stderr, "language %d text %u: not corrected: %s\n", language,
                        dc_misprints[i].id, text);
                ++problems;
            }
        }
    }
    ps2_ui_unload();
    printf("misprints: %u corrections, %d problems\n", count, problems);
    return problems != 0;
}
