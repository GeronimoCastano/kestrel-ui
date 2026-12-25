package org.libsdl.app;

import android.app.Activity;
import android.graphics.Rect;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeProvider;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import android.widget.FrameLayout;

/** Virtual accessibility nodes for the Kestrel surface. */
public final class KestrelAccessibility {
    private KestrelAccessibility() {}

    public static native void nativeActivate(int message);

    private static KestrelAccessibilityView overlay;

    public static void update(final String[] labels, final String[] values, final int[] types,
                              final float[] bounds, final int[] messages) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(() -> {
            if (overlay == null) {
                overlay = new KestrelAccessibilityView(activity);
                overlay.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
                overlay.setFocusable(false);
                overlay.setClickable(false);
                ViewGroup decor = (ViewGroup) activity.findViewById(android.R.id.content);
                int width = decor.getWidth() > 0 ? decor.getWidth() : activity.getWindow()
                    .getAttributes().width;
                int height = decor.getHeight() > 0 ? decor.getHeight() : activity.getWindow()
                    .getAttributes().height;
                FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(
                    width > 0 ? width : ViewGroup.LayoutParams.MATCH_PARENT,
                    height > 0 ? height : ViewGroup.LayoutParams.MATCH_PARENT);
                decor.addView(overlay, params);
                if (width > 0 && height > 0) overlay.layout(0, 0, width, height);
            }
            if (overlay.getParent() == null) {
                ViewGroup content = (ViewGroup) activity.findViewById(android.R.id.content);
                content.addView(overlay, new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            }
            if (overlay.getWidth() == 0 && overlay.getParent() instanceof View) {
                View parent = (View) overlay.getParent();
                overlay.layout(0, 0, parent.getWidth(), parent.getHeight());
            }
            overlay.bringToFront();
            overlay.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
            overlay.setNodes(labels, values, types, bounds, messages);
        });
    }

    private static final class KestrelAccessibilityView extends View {
        private String[] labels = new String[0];
        private String[] values = new String[0];
        private int[] types = new int[0];
        private float[] bounds = new float[0];
        private int[] messages = new int[0];

        KestrelAccessibilityView(Activity activity) {
            super(activity);
            setWillNotDraw(true);
        }

        void setNodes(String[] labels, String[] values, int[] types, float[] bounds, int[] messages) {
            this.labels = labels;
            this.values = values;
            this.types = types;
            this.bounds = bounds;
            this.messages = messages;
            helper.invalidateRoot();
        }

        private final androidx.customview.widget.ExploreByTouchHelper helper =
            new androidx.customview.widget.ExploreByTouchHelper(this) {
                @Override
                protected int getVirtualViewAt(float x, float y) {
                    /* Later nodes lie on top. A button wins over the text inside it. */
                    int found = HOST_ID;
                    for (int i = labels.length - 1; i >= 0; i--) {
                        float left = bounds[i * 4], top = bounds[i * 4 + 1];
                        if (x < left || y < top || x >= left + bounds[i * 4 + 2] || y >= top + bounds[i * 4 + 3]) continue;
                        if (messages[i] != 0 || types[i] == 2) return i;
                        if (found == HOST_ID) found = i;
                    }
                    return found;
                }

                @Override
                protected void getVisibleVirtualViews(java.util.List<Integer> virtualViewIds) {
                    for (int i = 0; i < labels.length; i++) virtualViewIds.add(i);
                }

                @Override
                protected void onPopulateNodeForVirtualView(int virtualViewId,
                        AccessibilityNodeInfoCompat node) {
                    if (virtualViewId < 0 || virtualViewId >= labels.length) {
                        node.setContentDescription("");
                        node.setBoundsInParent(new Rect(0, 0, 1, 1));
                        return;
                    }
                    if (types[virtualViewId] == 2) {
                        node.setClassName("android.widget.EditText");
                        node.setEditable(true);
                        node.setInputType(android.text.InputType.TYPE_CLASS_TEXT);
                    } else if (types[virtualViewId] == 1) {
                        node.setClassName("android.widget.Button");
                    } else {
                        node.setClassName("android.widget.TextView");
                    }
                    node.setText(labels[virtualViewId]);
                    node.setContentDescription(labels[virtualViewId]);
                    if (!values[virtualViewId].isEmpty()) node.setStateDescription(values[virtualViewId]);
                    node.setClickable(messages[virtualViewId] != 0);
                    node.setEnabled(true);
                    int base = virtualViewId * 4;
                    Rect rect = new Rect((int) bounds[base], (int) bounds[base + 1],
                        (int) (bounds[base] + bounds[base + 2]),
                        (int) (bounds[base + 1] + bounds[base + 3]));
                    node.setBoundsInParent(rect);
                    node.setBoundsInScreen(rect);
                    if (messages[virtualViewId] != 0) node.addAction(AccessibilityNodeInfoCompat.ACTION_CLICK);
                }

                @Override
                protected boolean onPerformActionForVirtualView(int virtualViewId, int action,
                        android.os.Bundle arguments) {
                    if (virtualViewId >= 0 && virtualViewId < messages.length &&
                        action == AccessibilityNodeInfoCompat.ACTION_CLICK && messages[virtualViewId] != 0) {
                        nativeActivate(messages[virtualViewId]);
                        return true;
                    }
                    return false;
                }
            };

        @Override
        public AccessibilityNodeProvider getAccessibilityNodeProvider() {
            return (AccessibilityNodeProvider) helper.getAccessibilityNodeProvider(this).getProvider();
        }

        @Override
        protected boolean dispatchHoverEvent(android.view.MotionEvent event) {
            return helper.dispatchHoverEvent(event) || super.dispatchHoverEvent(event);
        }

        @Override
        public boolean dispatchTouchEvent(android.view.MotionEvent event) {
            return false;
        }

        @Override
        public boolean onTouchEvent(android.view.MotionEvent event) {
            return false;
        }
        }
    }
