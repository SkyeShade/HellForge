#ifndef MOM_TEXT_H
#define MOM_TEXT_H
#include <stdint.h>
const char *mom_text(const char *in,unsigned max_characters);
const char *mom_upper(const char *in);
uint32_t mom_choice_id(const char *);
void mom_text_intern_with(const char *(*intern)(const char *));
void mom_external_text_reset(void);
#endif
