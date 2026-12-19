#include "kui/kui.h"
#include "../src/internal.h"
#include <stdlib.h>
#include <stdio.h>
/* Changing an ancestor's kind after identities were queried must match
 * constructing the final tree directly, including keyless sibling positions. */
static int check_shape_identities(KuiApp app) {
    KuiAppRec *record = kui_internal_app(app);
    uint64_t mutated[3];
    for (int pass = 0; pass < 2; pass++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_ROW, 0, "root");
        KuiNode parent = kui_node(app, pass ? KUI_TRIANGLE : KUI_BOX, root, "shape");
        KuiNode group = kui_node(app, KUI_COLUMN, parent, "nested");
        kui_node(app, KUI_BUTTON, group, NULL);
        kui_node(app, KUI_BUTTON, group, NULL);
        uint64_t first = kui_node_identity(record, 3);
        uint64_t second = kui_node_identity(record, 4);
        if (first == second) return 1;
        if (pass == 0) {
            kui_node_vector(app, parent, 0, 0, 3, 3, 1);
            if (kui_node_identity(record, 3) == first || kui_node_identity(record, 4) == second) return 1;
            kui_node_triangle(app, parent, 0, 0, 1, 1, 0, 1);
            for (int i = 0; i < 3; ++i) mutated[i] = kui_node_identity(record, 2 + i);
        } else {
            for (int i = 0; i < 3; ++i)
                if (mutated[i] != kui_node_identity(record, 2 + i)) return 1;
        }
        kui_frame_end(app);
    }
    return 0;
}
int main(void){
 setenv("KUI_HEADLESS","1",1);
 KuiApp app=kui_app_create("focus group",400,200,KUI_APP_HEADLESS);
 if(app==0) return 1;
 kui_frame_begin(app);
 KuiNode root=kui_node(app,KUI_ROW,0,"group");
 KuiNode a=kui_node(app,KUI_BUTTON,root,"a");
 KuiNode b=kui_node(app,KUI_BUTTON,root,"b");
 KuiNode c=kui_node(app,KUI_BUTTON,root,"c");
 kui_node_role(app,a,"radio"); kui_node_role(app,b,"radio"); kui_node_role(app,c,"radio");
 kui_frame_end(app);
 int failures=0;
 kui_focus(app,a);
 if(kui_focused(app)!=a) failures++;
 if(kui_focus_group_step(kui_internal_app(app),1)<0) failures++;
 KuiNode f=kui_focused(app);
 if(f!=b) failures++;
 if(kui_focus_group_step(kui_internal_app(app),1)<0 || kui_focused(app)!=c) failures++;
 if(kui_focus_group_step(kui_internal_app(app),1)<0 || kui_focused(app)!=a) failures++;
 if(kui_focus_group_step(kui_internal_app(app),-1)<0 || kui_focused(app)!=c) failures++;
 failures += check_shape_identities(app);
 printf("focus group: %s\n",failures?"FAIL":"PASS");
 kui_app_destroy(app);
 return failures?1:0;
}
