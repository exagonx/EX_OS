/* =============================================================================
 * appmenu.h - the Start menu file, /exwin/lib/applicazioni.cfg (voce 140)
 *
 * The user's format (30/11/2026): tags, read by tag and not by indentation.
 *
 *     <mainmenu>
 *       <submenu=Internet>
 *         <submenu=Posta> ... </submenu>       groups inside groups, any depth
 *         <program>
 *           <programname=Exilla>
 *           <programpath=/exwin/bin/exilla>
 *           <programicon=/exwin/icon/exilla_64.ico>
 *           <programram=1024>                  megabytes
 *           <autostart>                        starts when the desktop is ready
 *           <autostart=30>                     ... 30 seconds after it
 *           <root=1>                           runs as root: pm asks the
 *                                              user's password (voce 152)
 *         </program>
 *       </submenu>
 *     </mainmenu>
 *     <hiddenprogram>                          the same, not shown in the menu
 *       ...
 *     </hiddenprogram>
 *
 * A line whose first non-blank character is # is a comment. In a value the
 * characters < > & are written &lt; &gt; &amp;. A tag this version does not
 * know, inside a <program>, is kept as written and saved back.
 *
 * ! THE SAME SOURCE IS IN exwin.so AND IN netupdate (which is static), so it
 * uses only the libc. No fixed limits: the file is read whole, items and
 * levels have no maximum number.
 * ============================================================================= */
#ifndef EX_APPMENU_H
#define EX_APPMENU_H

typedef struct ExAppNode ExAppNode;
struct ExAppNode {
    int          group;          /* 1 = <submenu>, 0 = <program> */
    char        *name;           /* the submenu's name or programname */
    char        *path;           /* programpath */
    char        *icon;           /* programicon, or 0 */
    unsigned int ram;            /* programram in MB, 0 = not said */
    int          autostart;      /* -1 = no, else seconds after the desktop is ready */
    char        *other;          /* unknown tags of a program, as written, or 0 */
    void        *data;           /* the program's own (an icon...), not saved, not freed */
    ExAppNode   *parent, *first, *last, *next, *prev;
    int          root;           /* <root=1>: pm asks the password and starts it
                                  * as root (exwin.so 0.040, voce 152); last, so
                                  * the fields before keep their place */
};

/* menu: the <mainmenu> groups and programs; hidden: <hiddenprogram>. Both are
 * groups with no name. */
typedef struct {
    ExAppNode menu;
    ExAppNode hidden;
} ExAppMenu;

#define EX_APPMENU_CFG  "/exwin/lib/applicazioni.cfg"
#define EX_APPMENU_TXT  "/exwin/lib/applicazioni.txt"

/* Read a .cfg file. 0 on error, with the reason and the line in err. */
ExAppMenu *ex_appmenu_load(const char *path, char *err, unsigned int errlen);
/* Read the old applicazioni.txt ("Group/Name | path | icon | ram=N",
 * "@avvio path"): the groups by the part before each "/", @avvio becomes
 * <autostart> on that program (or a hidden program if it is not in the menu). */
ExAppMenu *ex_appmenu_load_txt(const char *path, char *err, unsigned int errlen);
/* Load the menu as the desktop does: the .cfg, or the .txt if only that is
 * there. *from_txt (if given) says which. */
ExAppMenu *ex_appmenu_load_system(int *from_txt, char *err, unsigned int errlen);
/* Write it whole to path.tmp and rename it over path: a half-written menu
 * is never left. 0 = done. */
int        ex_appmenu_save(const ExAppMenu *m, const char *path, char *err, unsigned int errlen);
ExAppMenu *ex_appmenu_new(void);
void       ex_appmenu_free(ExAppMenu *m);

/* A new item at the end of group `in` (after `after` if not 0). */
ExAppNode *ex_appmenu_add(ExAppNode *in, ExAppNode *after, int group, const char *name);
/* The group "A/B/C" under `in`, made if `create` and missing. */
ExAppNode *ex_appmenu_group(ExAppNode *in, const char *path, int create);
/* The first program with this programpath, menu then hidden. */
ExAppNode *ex_appmenu_find(ExAppMenu *m, const char *program_path);
/* Remove an item and everything under it. */
void       ex_appmenu_remove(ExAppNode *n);
/* Move an item into group `in`, after `after` (0 = first). Refused (-1) into
 * itself or into one of its own groups. */
int        ex_appmenu_move(ExAppNode *n, ExAppNode *in, ExAppNode *after);
/* Change a text field; s = 0 or "" clears it (not the name). 0 = done. */
#define EX_APP_NAME  0
#define EX_APP_PATH  1
#define EX_APP_ICON  2
int        ex_appmenu_set(ExAppNode *n, int field, const char *s);
/* A line of the old form "Group/Sub/Name | path | icon | ram=N" (the `menu`
 * key of netupdate's catalog) added at the end of its group, the groups made
 * if missing. The new program, or 0 (out of memory, not a program line). */
ExAppNode *ex_appmenu_add_line(ExAppMenu *m, const char *line);
/* Programs of src whose path is not in dst are added to dst, in the group of
 * the same names (made if missing) and the same part (menu or hidden), with
 * everything they have; keep(path) = 0 leaves one out (a program no longer on
 * the disk). For programs in both, `how` says what of src wins:
 * EX_MERGE_AUTOSTART its <autostart>, EX_MERGE_HIDDEN being hidden or not;
 * a <root=1> of src always goes into dst (exwin.so 0.040).
 * Returns how many were added. */
#define EX_MERGE_AUTOSTART 1
#define EX_MERGE_HIDDEN    2
int        ex_appmenu_merge(ExAppMenu *dst, const ExAppMenu *src, int (*keep)(const char *path), int how);
/* The file as ex_appmenu_save writes it, malloc'd and 0-terminated; *len its
 * length. 0 if out of memory. */
char      *ex_appmenu_text(const ExAppMenu *m, unsigned int *len);
/* How many programs under a group (all levels). */
unsigned int ex_appmenu_count(const ExAppNode *in);

#endif
