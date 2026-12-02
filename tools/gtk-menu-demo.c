/* A GTK 3 window with its File menu open and an item under the pointer, for
 * tools/screenshots.sh, which opens the menu with F10; the second item is
 * then selected (as under the pointer): shows the accent in GTK menus
 * (gtk.css from Settings > Appearance).
 *   cc tools/gtk-menu-demo.c $(pkg-config --cflags --libs gtk+-3.0)
 */
#include <gtk/gtk.h>

static GtkWidget *submenu, *second;

static gboolean select_item(gpointer data)
{
	(void)data;
	if (gtk_widget_get_mapped(submenu))
		gtk_menu_shell_select_item(GTK_MENU_SHELL(submenu), second);
	return G_SOURCE_CONTINUE;
}

int main(int argc, char **argv)
{
	gtk_init(&argc, &argv);
	GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(win), "GTK menus");
	gtk_window_set_default_size(GTK_WINDOW(win), 520, 320);
	g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	GtkWidget *menubar = gtk_menu_bar_new();
	GtkWidget *file_item = gtk_menu_item_new_with_mnemonic("_File");
	submenu = gtk_menu_new();
	const char *items[] = {"New", "Open…", "Save", "Save As…", "Quit"};
	for (int i = 0; i < 5; i++) {
		GtkWidget *it = gtk_menu_item_new_with_label(items[i]);
		gtk_menu_shell_append(GTK_MENU_SHELL(submenu), it);
		if (i == 1)
			second = it;
	}
	gtk_menu_item_set_submenu(GTK_MENU_ITEM(file_item), submenu);
	gtk_menu_shell_append(GTK_MENU_SHELL(menubar), file_item);
	gtk_menu_shell_append(GTK_MENU_SHELL(menubar), gtk_menu_item_new_with_mnemonic("_Edit"));
	gtk_menu_shell_append(GTK_MENU_SHELL(menubar), gtk_menu_item_new_with_mnemonic("_Help"));
	gtk_box_pack_start(GTK_BOX(box), menubar, FALSE, FALSE, 0);
	GtkWidget *entry = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(entry), "Selected text");
	gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 12);
	gtk_container_add(GTK_CONTAINER(win), box);
	gtk_widget_show_all(win);
	g_timeout_add(300, select_item, NULL);
	gtk_main();
	return 0;
}
