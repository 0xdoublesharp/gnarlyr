#include "mixtape_ui_private.h"

#include <stddef.h>

#include "cassette_art.h"
#include "core/i18n.h"
#include "core/utf8.h"
#include "home_art.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/message_screen.h"

const char *mixtape_ui_name_view(const char *name, const Font *font, int width)
{
    while (*name != 0 && text_width(font, name) > width) {
        (void)utf8_next(&name);
    }
    return name;
}

static void draw_name(const MixtapeUi *ui, Canvas *canvas)
{
    const Theme *theme = ui->config.theme;
    Rect area = theme_content_area(theme);
    canvas_fill_rect(canvas, area, theme->colors.background);
    TextStyle style = {.font = theme->fonts.body, .color = theme->colors.text};
    area.x += theme->metrics.padding;
    area.y += theme->metrics.padding;
    area.width -= 2 * theme->metrics.padding;
    area.height = theme->metrics.row_height;
    label_draw(canvas, style,
               (Label){area, mixtape_ui_name_view(ui->name, style.font, area.width)});
    int count = (int)sizeof MIX_NAME_CHARACTERS - 1;
    char letter[] = "    [ ]    ";
    char space[] = "    [·]    ";
    char *selected = ui->character == 0 ? space : letter;
    int right = ui->character == 0 ? 9 : 8;
    selected[0] = MIX_NAME_CHARACTERS[(ui->character + count - 2) % count];
    selected[2] = MIX_NAME_CHARACTERS[(ui->character + count - 1) % count];
    letter[5] = MIX_NAME_CHARACTERS[ui->character];
    selected[right] = MIX_NAME_CHARACTERS[(ui->character + 1) % count];
    selected[right + 2] = MIX_NAME_CHARACTERS[(ui->character + 2) % count];
    area.y += area.height;
    label_draw(canvas, style, (Label){area, selected});
    static const FooterHint hints[] = {{FOOTER_KEY_PLAY, STR_HINT_ADD},
                                       {FOOTER_KEY_MENU, STR_HINT_ERASE},
                                       {FOOTER_KEY_HOLD_PLAY, STR_HINT_SAVE}};
    FooterHints footer = {
        .items = hints, .count = sizeof hints / sizeof *hints, .align = FOOTER_ALIGN_START};
    footer_hints_draw(canvas, theme, footer_hints_area(theme, theme_content_area(theme), footer),
                      footer);
}

static void draw_art(const MixtapeUi *ui, Canvas *canvas)
{
    const Theme *theme = ui->config.theme;
    Rect content = theme_content_area(theme);
    int rows = ui->model.count(ui) - ui->list.top;
    rows = rows < ui->list.visible_rows ? rows : ui->list.visible_rows;
    int top = content.y + rows * list_view_row_height(&ui->list) + theme->metrics.padding;
    int room = content.y + content.height - top - theme->metrics.padding;
    if (ui->mode != MIXTAPE_LIST || room < CASSETTE_HEIGHT * 3 / 4) {
        return;
    }
    int limit = CASSETTE_HEIGHT * 3 / 2;
    int height = room < limit ? room : limit;
    int width = height * CASSETTE_WIDTH / CASSETTE_HEIGHT;
    Rect tape = {content.x + (content.width - width) / 2, top + (room - height) / 2, width, height};
    int floor = tape.y + height * 3 / 4;
    int drop = content.y + content.height - floor;
    int span = height > drop ? height : drop;
    Canvas ground = canvas_clipped(canvas, (Rect){content.x, floor, content.width, drop});
    home_art_draw_backdrop(&ground, (Rect){content.x, floor - span, content.width, 2 * span},
                           theme);
    cassette_art_draw(canvas, tape, theme,
                      (CassetteTape){.position_ms = 1, .duration_ms = 2, .label = ""});
    Rect stripe = {tape.x + width / 10, tape.y + height / 6, width * 8 / 10, height / 20};
    canvas_fill_rect(canvas, stripe, theme->colors.accent_alt);
    stripe.y += stripe.height + 1;
    canvas_fill_rect(canvas, stripe, theme->colors.accent);
}

void mixtape_draw(void *context, Canvas *canvas)
{
    const MixtapeUi *ui = context;
    if (mixtape_ui_busy(ui)) {
        MessageScreen message;
        StringId title = ui->purpose == MIX_EXPORT_PLAYLIST ? STR_SAVING_PLAYLIST
                         : ui->stage >= MIXTAPE_OPEN        ? STR_OPENING_MIXTAPE
                                                            : STR_SAVING_MIXTAPE;
        Screen *screen =
            message_screen_init(&message, (MessageConfig){.title = i18n_text(title),
                                                          .message = i18n_text(STR_BACK_CANCELS),
                                                          .theme = ui->config.theme,
                                                          .motion = ui->config.motion});
        screen->draw(screen->context, canvas);
        return;
    }
    header_draw(canvas, ui->config.theme, ui->screen.title);
    if (ui->mode == MIXTAPE_NAME) {
        draw_name(ui, canvas);
    } else {
        list_view_draw(&ui->list, canvas, theme_content_area(ui->config.theme), ui->now_ms);
        draw_art(ui, canvas);
    }
}
