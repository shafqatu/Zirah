/*
 * A Secret Service client for the tests, through libsecret as other programs
 * use it (Mail's schema and calls exactly), plus raw D-Bus for the "plain"
 * session that libsecret never picks itself.
 *
 *   store ACCOUNT KEY SECRET        secret_password_store_sync into "default"
 *   lookup ACCOUNT KEY              prints the secret; exit 1 if none
 *   clear ACCOUNT                   secret_password_clear_sync
 *   search ACCOUNT                  search all (unlocking, loading secrets); prints "N items" and the secrets
 *   lock                            lock the default collection
 *   dh-loop N ACCOUNT KEY EXPECTED  N fresh DH sessions, each reading the secret
 *   plain-store ACCOUNT KEY SECRET [SCHEMA]
 *                                   OpenSession("plain") + CreateItem (xdg:schema SCHEMA, else Mail's)
 *   plain-lookup ACCOUNT KEY        OpenSession("plain") + SearchItems + GetSecrets
 *   site-lookup SITE                a Passwords login by its site (schema org.zirah.Passwords)
 *   after SECS COMMAND …            waits first, then the command (a program that asks later: its
 *                                   file replaced meanwhile, /usr merged again by an add-on)
 */
#include <libsecret/secret.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const SecretSchema *mail_schema(void)
{
    static const SecretSchema s = {
        "org.zirah.Mail", SECRET_SCHEMA_NONE,
        {{"account", SECRET_SCHEMA_ATTRIBUTE_STRING}, {"key", SECRET_SCHEMA_ATTRIBUTE_STRING}, {NULL, 0}},
        0, NULL, NULL, NULL, NULL, NULL, NULL, NULL};
    return &s;
}

static const SecretSchema *passwords_schema(void)
{
    static const SecretSchema s = {
        "org.zirah.Passwords", SECRET_SCHEMA_NONE,
        {{"site", SECRET_SCHEMA_ATTRIBUTE_STRING}, {NULL, 0}},
        0, NULL, NULL, NULL, NULL, NULL, NULL, NULL};
    return &s;
}

static int fail(GError *e, const char *what)
{
    fprintf(stderr, "ss-client: %s: %s\n", what, e ? e->message : "failed");
    if (e) g_error_free(e);
    return 2;
}

static GDBusConnection *bus(void)
{
    return g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
}

static char *plain_session(GDBusConnection *c)
{
    GError *e = NULL;
    GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.secrets", "/org/freedesktop/secrets", "org.freedesktop.Secret.Service",
                                              "OpenSession", g_variant_new("(sv)", "plain", g_variant_new_string("")),
                                              G_VARIANT_TYPE("(vo)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, &e);
    if (!r) { fail(e, "OpenSession plain"); return NULL; }
    char *path = NULL;
    GVariant *out = NULL;
    g_variant_get(r, "(vo)", &out, &path);
    g_variant_unref(out);
    g_variant_unref(r);
    return path;
}

int main(int argc, char **argv)
{
    if (argc > 3 && !strcmp(argv[1], "after")) {
        sleep((unsigned)atoi(argv[2]));
        argv += 2;
        argc -= 2;
    }
    if (argc < 2) return 64;
    const char *cmd = argv[1];
    GError *e = NULL;

    if (!strcmp(cmd, "store") && argc == 5) {
        char label[256];
        snprintf(label, sizeof label, "Zirah Mail: %s %s", argv[2], argv[3]);
        if (!secret_password_store_sync(mail_schema(), SECRET_COLLECTION_DEFAULT, label, argv[4], NULL, &e, "account", argv[2], "key",
                                        argv[3], NULL))
            return fail(e, "store");
        return 0;
    }
    if (!strcmp(cmd, "lookup") && argc == 4) {
        gchar *v = secret_password_lookup_sync(mail_schema(), NULL, &e, "account", argv[2], "key", argv[3], NULL);
        if (e) return fail(e, "lookup");
        if (!v) { printf("(none)\n"); return 1; }
        printf("%s\n", v);
        secret_password_free(v);
        return 0;
    }
    if (!strcmp(cmd, "clear") && argc == 3) {
        gboolean ok = secret_password_clear_sync(mail_schema(), NULL, &e, "account", argv[2], NULL);
        if (e) return fail(e, "clear");
        printf("%s\n", ok ? "cleared" : "nothing");
        return 0;
    }
    if (!strcmp(cmd, "site-lookup") && argc == 3) {
        gchar *v = secret_password_lookup_sync(passwords_schema(), NULL, &e, "site", argv[2], NULL);
        if (e) return fail(e, "site-lookup");
        if (!v) { printf("(none)\n"); return 1; }
        printf("%s\n", v);
        secret_password_free(v);
        return 0;
    }
    if (!strcmp(cmd, "search") && argc == 3) {
        SecretService *svc = secret_service_get_sync(SECRET_SERVICE_OPEN_SESSION, NULL, &e);
        if (!svc) return fail(e, "service");
        GHashTable *attrs = secret_attributes_build(mail_schema(), "account", argv[2], NULL);
        GList *items = secret_service_search_sync(svc, mail_schema(), attrs,
                                                  SECRET_SEARCH_ALL | SECRET_SEARCH_UNLOCK | SECRET_SEARCH_LOAD_SECRETS, NULL, &e);
        g_hash_table_unref(attrs);
        if (e) return fail(e, "search");
        printf("%u items\n", g_list_length(items));
        for (GList *l = items; l; l = l->next) {
            SecretValue *v = secret_item_get_secret(l->data);
            printf("%s\n", v ? secret_value_get_text(v) : "(locked)");
            if (v) secret_value_unref(v);
        }
        g_list_free_full(items, g_object_unref);
        g_object_unref(svc);
        return 0;
    }
    if (!strcmp(cmd, "lock") && argc == 2) {
        SecretService *svc = secret_service_get_sync(SECRET_SERVICE_OPEN_SESSION, NULL, &e);
        if (!svc) return fail(e, "service");
        SecretCollection *col = secret_collection_for_alias_sync(svc, SECRET_COLLECTION_DEFAULT, SECRET_COLLECTION_NONE, NULL, &e);
        if (!col) return fail(e, "default collection");
        GList *list = g_list_append(NULL, col);
        GList *locked = NULL;
        secret_service_lock_sync(svc, list, NULL, &locked, &e);
        if (e) return fail(e, "lock");
        printf("locked %u\n", g_list_length(locked));
        g_list_free_full(locked, g_object_unref);
        g_list_free(list);
        g_object_unref(col);
        g_object_unref(svc);
        return 0;
    }
    if (!strcmp(cmd, "dh-loop") && argc == 6) {
        const int n = atoi(argv[2]);
        GHashTable *attrs = secret_attributes_build(mail_schema(), "account", argv[3], "key", argv[4], NULL);
        int bad = 0;
        for (int i = 0; i < n; ++i) {
            /* A new proxy each time: a new DH key exchange each time. */
            SecretService *svc = secret_service_open_sync(SECRET_TYPE_SERVICE, NULL, SECRET_SERVICE_OPEN_SESSION, NULL, &e);
            if (!svc) return fail(e, "open");
            if (strcmp(secret_service_get_session_algorithms(svc), "dh-ietf1024-sha256-aes128-cbc-pkcs7") != 0) {
                fprintf(stderr, "ss-client: session is %s\n", secret_service_get_session_algorithms(svc));
                return 3;
            }
            SecretValue *v = secret_service_lookup_sync(svc, mail_schema(), attrs, NULL, &e);
            if (e) return fail(e, "lookup");
            if (!v || strcmp(secret_value_get_text(v), argv[5]) != 0) ++bad;
            if (v) secret_value_unref(v);
            g_object_unref(svc);
        }
        g_hash_table_unref(attrs);
        printf("%d of %d wrong\n", bad, n);
        return bad ? 1 : 0;
    }
    if (!strcmp(cmd, "plain-store") && (argc == 5 || argc == 6)) {
        GDBusConnection *c = bus();
        char *session = c ? plain_session(c) : NULL;
        if (!session) return 2;
        GVariantBuilder attrs, props;
        g_variant_builder_init(&attrs, G_VARIANT_TYPE("a{ss}"));
        g_variant_builder_add(&attrs, "{ss}", "xdg:schema", argc == 6 ? argv[5] : "org.zirah.Mail");
        g_variant_builder_add(&attrs, "{ss}", "account", argv[2]);
        g_variant_builder_add(&attrs, "{ss}", "key", argv[3]);
        g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&props, "{sv}", "org.freedesktop.Secret.Item.Label", g_variant_new_string("plain"));
        g_variant_builder_add(&props, "{sv}", "org.freedesktop.Secret.Item.Attributes", g_variant_builder_end(&attrs));
        GVariant *secret = g_variant_new("(o@ay@ays)", session, g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, "", 0, 1),
                                         g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, argv[4], strlen(argv[4]), 1), "text/plain");
        GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.secrets", "/org/freedesktop/secrets/aliases/default",
                                                  "org.freedesktop.Secret.Collection", "CreateItem",
                                                  g_variant_new("(a{sv}@(oayays)b)", &props, secret, TRUE), G_VARIANT_TYPE("(oo)"),
                                                  G_DBUS_CALL_FLAGS_NONE, -1, NULL, &e);
        if (!r) return fail(e, "CreateItem");
        g_variant_unref(r);
        return 0;
    }
    if (!strcmp(cmd, "plain-lookup") && argc == 4) {
        GDBusConnection *c = bus();
        char *session = c ? plain_session(c) : NULL;
        if (!session) return 2;
        GVariantBuilder attrs;
        g_variant_builder_init(&attrs, G_VARIANT_TYPE("a{ss}"));
        g_variant_builder_add(&attrs, "{ss}", "account", argv[2]);
        g_variant_builder_add(&attrs, "{ss}", "key", argv[3]);
        GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.secrets", "/org/freedesktop/secrets", "org.freedesktop.Secret.Service",
                                                  "SearchItems", g_variant_new("(a{ss})", &attrs), G_VARIANT_TYPE("(aoao)"),
                                                  G_DBUS_CALL_FLAGS_NONE, -1, NULL, &e);
        if (!r) return fail(e, "SearchItems");
        GVariant *unlocked = g_variant_get_child_value(r, 0);
        GVariant *secrets = g_dbus_connection_call_sync(c, "org.freedesktop.secrets", "/org/freedesktop/secrets",
                                                        "org.freedesktop.Secret.Service", "GetSecrets",
                                                        g_variant_new("(@aoo)", unlocked, session), G_VARIANT_TYPE("(a{o(oayays)})"),
                                                        G_DBUS_CALL_FLAGS_NONE, -1, NULL, &e);
        if (!secrets) return fail(e, "GetSecrets");
        GVariant *dict = g_variant_get_child_value(secrets, 0);
        if (g_variant_n_children(dict) == 0) { printf("(none)\n"); return 1; }
        GVariant *entry = g_variant_get_child_value(dict, 0);
        GVariant *secret = g_variant_get_child_value(entry, 1);
        GVariant *value = g_variant_get_child_value(secret, 2);
        gsize n = 0;
        const char *bytes = g_variant_get_fixed_array(value, &n, 1);
        printf("%.*s\n", (int)n, bytes);
        return 0;
    }
    fprintf(stderr, "ss-client: unknown command\n");
    return 64;
}
