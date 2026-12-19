#include "kui/kui_dom.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    KuiDom *dom = kui_dom_create();
    CHECK(dom != NULL);
    KuiDomNode *html = kui_dom_element(dom, "html");
    KuiDomNode *body = kui_dom_element(dom, "body");
    CHECK(kui_dom_append(dom, html, body));
    KuiDomNode *title = kui_dom_element(dom, "h1");
    kui_dom_set_attribute(dom, title, "id", "title");
    kui_dom_class_add(dom, title, "hero");
    kui_dom_class_add(dom, title, "large");
    kui_dom_append(dom, body, title);
    KuiDomNode *paragraph = kui_dom_element(dom, "p");
    kui_dom_class_add(dom, paragraph, "sub");
    kui_dom_append(dom, body, paragraph);
    KuiDomNode *button = kui_dom_element(dom, "button");
    kui_dom_set_attribute(dom, button, "id", "save");
    kui_dom_set_attribute(dom, button, "data-role", "save");
    kui_dom_class_add(dom, button, "primary");
    kui_dom_append(dom, body, button);
    KuiDomNode *text = kui_dom_text(dom, "Save changes");
    CHECK(kui_dom_append(dom, button, text));

    CHECK(kui_dom_query(dom, html, "#title") == title);
    CHECK(kui_dom_query(dom, html, ".hero") == title);
    CHECK(kui_dom_query(dom, html, "button.primary") == button);
    CHECK(kui_dom_query(dom, html, "p.sub") == paragraph);
    CHECK(kui_dom_query(dom, html, "body > p") == paragraph);
    CHECK(kui_dom_query(dom, html, "html body h1") == title);
    CHECK(kui_dom_query(dom, html, "body > #title") == title);
    CHECK(kui_dom_query(dom, html, "[data-role=save]") == button);
    CHECK(kui_dom_query(dom, html, "[data-missing]") == NULL);

    unsigned long long version = kui_dom_version(dom);
    CHECK(kui_dom_class_toggle(dom, title, "hero") == false);
    CHECK(kui_dom_version(dom) > version);
    CHECK(!kui_dom_class_contains(title, "hero"));
    CHECK(kui_dom_query(dom, html, ".hero") == NULL);
    CHECK(kui_dom_class_toggle(dom, title, "hero") == true);
    CHECK(kui_dom_class_contains(title, "hero"));

    CHECK(kui_dom_add_rule(dom, "p", "color", "black"));
    CHECK(kui_dom_add_rule(dom, ".sub", "color", "blue"));
    CHECK(kui_dom_add_rule(dom, "#title", "color", "red"));
    CHECK(strcmp(kui_dom_computed(dom, paragraph, "color"), "blue") == 0);
    CHECK(strcmp(kui_dom_computed(dom, title, "color"), "red") == 0);
    CHECK(kui_dom_set_inline(dom, title, "color", "green"));
    CHECK(strcmp(kui_dom_computed(dom, title, "color"), "green") == 0);
    CHECK(kui_dom_add_rule(dom, "p:hover", "color", "lime"));
    CHECK(strcmp(kui_dom_computed(dom, paragraph, "color"), "") != 0);
    CHECK(kui_dom_set_state(dom, paragraph, "hover", true));
    CHECK(strcmp(kui_dom_computed(dom, paragraph, "color"), "lime") == 0);
    CHECK(kui_dom_set_state(dom, paragraph, "hover", false));
    CHECK(kui_dom_add_rule(dom, "h1:first-child", "color", "red"));
    CHECK(kui_dom_matches_selector(title, "h1:first-child", NULL));
    CHECK(!kui_dom_matches_selector(title, "h1:not(.hero)", NULL));
    CHECK(kui_dom_matches_selector(title, "h1:not(.missing)", NULL));
    CHECK(kui_dom_matches_selector(paragraph, "p:nth-of-type(1)", NULL));
    CHECK(!kui_dom_matches_selector(paragraph, "p:nth-of-type(2)", NULL));
    CHECK(strcmp(kui_dom_computed(dom, title, "color"), "green") == 0);
    CHECK(kui_dom_add_rule(dom, "h1 + p", "font-style", "italic"));
    CHECK(kui_dom_matches_selector(paragraph, "h1 + p", NULL));
    CHECK(kui_dom_add_rule(dom, ".sub", "color", "navy"));
    CHECK(strcmp(kui_dom_computed(dom, paragraph, "color"), "navy") == 0);
    KuiDomNode *emphasis_text = kui_dom_element(dom, "em");
    kui_dom_append(dom, paragraph, emphasis_text);
    CHECK(strcmp(kui_dom_computed(dom, emphasis_text, "color"), "navy") == 0);
    CHECK(strcmp(kui_dom_computed(dom, emphasis_text, "background-color"), "") == 0);

    KuiDomNode *emphasis = kui_dom_element(dom, "em");
    CHECK(kui_dom_insert_before(dom, body, emphasis, paragraph));
    CHECK(kui_dom_first_child(body) == title);
    CHECK(kui_dom_next_sibling(title) == emphasis);
    CHECK(kui_dom_next_sibling(emphasis) == paragraph);
    CHECK(kui_dom_remove(dom, emphasis));
    CHECK(kui_dom_next_sibling(title) == paragraph);

    CHECK(kui_dom_set_text(dom, paragraph, "Updated copy"));
    KuiDomNode *child = kui_dom_first_child(paragraph);
    CHECK(child != NULL && kui_dom_is_text(child));
    CHECK(strcmp(kui_dom_text_value(child), "Updated copy") == 0);

    KuiDom *foreign = kui_dom_create();
    KuiDomNode *other = kui_dom_element(foreign, "other");
    CHECK(!kui_dom_append(dom, body, other));
    CHECK(!kui_dom_remove(foreign, paragraph));
    CHECK(!kui_dom_insert_before(dom, child, paragraph, NULL));
    CHECK(kui_dom_parent(paragraph) == body);
    CHECK(kui_dom_node_index(foreign, child) == -1);
    kui_dom_destroy(foreign);

    /* Replacement must be atomic even when allocation hits the live-node cap. */
    while (kui_dom_element(dom, "i")) {}
    unsigned long long full_version = kui_dom_version(dom);
    CHECK(!kui_dom_set_text(dom, paragraph, "replacement"));
    CHECK(kui_dom_version(dom) == full_version && kui_dom_first_child(paragraph) == child);
    CHECK(kui_dom_set_text(dom, paragraph, ""));
    CHECK(kui_dom_first_child(paragraph) == NULL && kui_dom_parent(child) == NULL);

    kui_dom_destroy(dom);
    if (failures != 0) return 1;
    printf("dom tests passed\n");
    return 0;
}
