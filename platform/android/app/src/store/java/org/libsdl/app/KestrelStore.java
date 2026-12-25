package org.libsdl.app;

import android.app.Activity;
import android.app.Application;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import com.android.billingclient.api.AcknowledgePurchaseParams;
import com.android.billingclient.api.BillingClient;
import com.android.billingclient.api.BillingClient.BillingResponseCode;
import com.android.billingclient.api.BillingClient.ProductType;
import com.android.billingclient.api.BillingClientStateListener;
import com.android.billingclient.api.BillingFlowParams;
import com.android.billingclient.api.BillingResult;
import com.android.billingclient.api.ConsumeParams;
import com.android.billingclient.api.PendingPurchasesParams;
import com.android.billingclient.api.ProductDetails;
import com.android.billingclient.api.Purchase;
import com.android.billingclient.api.QueryProductDetailsParams;
import com.android.billingclient.api.QueryPurchasesParams;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Google Play for the Kestrel engine (engine/src/store/store_android.c), with the Play Billing Library. Only an app
 * that uses kui.store has this class and the library. Everything runs on the main thread.
 */
public final class KestrelStore {
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static KestrelStore shared;

    private final Map<String, String> wanted = new LinkedHashMap<>(); // a product and its letter: o, c or s
    private final Map<String, ProductDetails> details = new LinkedHashMap<>();
    private final Map<String, Purchase> purchases = new LinkedHashMap<>(); // by token
    private final Set<String> done = new HashSet<>(); // tokens that Google knows to be acknowledged
    private final Set<String> used = new HashSet<>(); // tokens that the app has handed over
    private final BillingClient client;
    private String status = "loading", why = "", buying = "", problem = "";
    private boolean connecting;

    static native void nativeTell(byte[] json);

    public static void open(final byte[] products) {
        MAIN.post(() -> {
            if (shared == null) shared = new KestrelStore();
            shared.start(new String(products, StandardCharsets.UTF_8));
        });
    }

    public static void buy(final byte[] product) { MAIN.post(() -> { if (shared != null) shared.ask(new String(product, StandardCharsets.UTF_8)); }); }
    public static void finish(final byte[] purchase) { MAIN.post(() -> { if (shared != null) shared.consume(new String(purchase, StandardCharsets.UTF_8)); }); }
    public static void restore() { MAIN.post(() -> { if (shared != null) shared.again(); }); }

    private KestrelStore() {
        Activity activity = SDLActivity.mSingleton;
        client = BillingClient.newBuilder(activity.getApplicationContext())
            .enablePendingPurchases(PendingPurchasesParams.newBuilder().enableOneTimeProducts().build())
            .enableAutoServiceReconnection()
            .setListener((result, list) -> MAIN.post(() -> bought(result, list)))
            .build();
        // A purchase of another device, or one that a shop took cash for, shows when the person comes back.
        activity.getApplication().registerActivityLifecycleCallbacks(new Application.ActivityLifecycleCallbacks() {
            @Override public void onActivityResumed(Activity who) { if (who == SDLActivity.mSingleton && client.isReady()) refresh(); }
            @Override public void onActivityCreated(Activity who, Bundle state) {}
            @Override public void onActivityStarted(Activity who) {}
            @Override public void onActivityPaused(Activity who) {}
            @Override public void onActivityStopped(Activity who) {}
            @Override public void onActivitySaveInstanceState(Activity who, Bundle state) {}
            @Override public void onActivityDestroyed(Activity who) {}
        });
    }

    private void start(String list) {
        wanted.clear();
        details.clear();
        for (String line : list.split("\n")) if (line.length() > 2) wanted.put(line.substring(2), line.substring(0, 1));
        connect();
    }

    private void again() {
        problem = "";
        if (client.isReady() && status.equals("ready")) refresh(); else connect();
    }

    private void connect() {
        if (connecting) return;
        status = "loading";
        report();
        if (client.isReady()) { load(); return; }
        connecting = true;
        client.startConnection(new BillingClientStateListener() {
            @Override public void onBillingSetupFinished(BillingResult result) {
                MAIN.post(() -> {
                    connecting = false;
                    if (result.getResponseCode() == BillingResponseCode.OK) load(); else fail(result);
                });
            }
            @Override public void onBillingServiceDisconnected() {
                MAIN.post(() -> { if (connecting) { connecting = false; fail(null); } });
            }
        });
    }

    private static String said(BillingResult result) {
        if (result == null) return "Google Play closed the connection";
        switch (result.getResponseCode()) {
            case BillingResponseCode.BILLING_UNAVAILABLE: return "Google Play cannot sell on this device. Sign in to the Play Store and try again";
            case BillingResponseCode.NETWORK_ERROR:
            case BillingResponseCode.SERVICE_UNAVAILABLE:
            case BillingResponseCode.SERVICE_DISCONNECTED: return "Google Play cannot be reached. Check the connection and try again";
            case BillingResponseCode.ITEM_UNAVAILABLE: return "Google Play does not sell this product here";
            case BillingResponseCode.ITEM_ALREADY_OWNED: return "You have this already";
            default: return "Google Play could not do this (" + result.getResponseCode() + ")";
        }
    }

    private void fail(BillingResult result) {
        status = "failed";
        why = said(result);
        report();
    }

    private void load() {
        details.clear();
        List<QueryProductDetailsParams.Product> once = new ArrayList<>(), regular = new ArrayList<>();
        for (Map.Entry<String, String> entry : wanted.entrySet()) {
            boolean subscription = entry.getValue().equals("s");
            (subscription ? regular : once).add(QueryProductDetailsParams.Product.newBuilder()
                .setProductId(entry.getKey()).setProductType(subscription ? ProductType.SUBS : ProductType.INAPP).build());
        }
        ask(once, () -> ask(regular, () -> {
            status = details.isEmpty() ? "failed" : "ready";
            why = details.isEmpty() ? "Google Play knows none of these products" : "";
            refresh();
        }));
    }

    /** Google Play takes one type of product in a question. */
    private void ask(List<QueryProductDetailsParams.Product> products, Runnable then) {
        if (products.isEmpty()) { then.run(); return; }
        client.queryProductDetailsAsync(QueryProductDetailsParams.newBuilder().setProductList(products).build(), (result, answer) -> MAIN.post(() -> {
            if (result.getResponseCode() != BillingResponseCode.OK) { fail(result); return; }
            for (ProductDetails product : answer.getProductDetailsList()) details.put(product.getProductId(), product);
            then.run();
        }));
    }

    private void refresh() {
        final Map<String, Purchase> found = new LinkedHashMap<>();
        held(ProductType.INAPP, found, () -> held(ProductType.SUBS, found, () -> {
            purchases.clear();
            purchases.putAll(found);
            settle();
        }));
    }

    private void held(String type, Map<String, Purchase> into, Runnable then) {
        client.queryPurchasesAsync(QueryPurchasesParams.newBuilder().setProductType(type).build(), (result, list) -> MAIN.post(() -> {
            // An answer that failed must not take away what the person bought.
            if (result.getResponseCode() != BillingResponseCode.OK) { report(); return; }
            for (Purchase purchase : list) into.put(purchase.getPurchaseToken(), purchase);
            then.run();
        }));
    }

    private void bought(BillingResult result, List<Purchase> list) {
        int code = result.getResponseCode();
        buying = "";
        if (code == BillingResponseCode.OK && list != null) {
            for (Purchase purchase : list) purchases.put(purchase.getPurchaseToken(), purchase);
            settle();
        } else if (code == BillingResponseCode.ITEM_ALREADY_OWNED) {
            problem = said(result);
            refresh();
        } else {
            if (code != BillingResponseCode.USER_CANCELED && code != BillingResponseCode.OK) problem = said(result);
            report();
        }
    }

    private boolean consumed(Purchase purchase) {
        for (String product : purchase.getProducts()) if ("c".equals(wanted.get(product))) return true;
        return false;
    }

    /** Google gives the money back after three days unless the app says that it handed the purchase over. */
    private void settle() {
        for (Purchase purchase : purchases.values()) {
            String token = purchase.getPurchaseToken();
            // Whatever did not reach Google the last time goes there again.
            if (used.contains(token)) { spend(token); continue; }
            if (purchase.getPurchaseState() != Purchase.PurchaseState.PURCHASED || purchase.isAcknowledged() || consumed(purchase) || !done.add(token)) continue;
            client.acknowledgePurchase(AcknowledgePurchaseParams.newBuilder().setPurchaseToken(token).build(),
                result -> MAIN.post(() -> { if (result.getResponseCode() != BillingResponseCode.OK) done.remove(token); }));
        }
        report();
    }

    private void consume(String token) {
        if (purchases.containsKey(token) && used.add(token)) spend(token);
    }

    private void spend(String token) {
        client.consumeAsync(ConsumeParams.newBuilder().setPurchaseToken(token).build(), (result, used) -> MAIN.post(() -> {
            if (result.getResponseCode() == BillingResponseCode.OK || result.getResponseCode() == BillingResponseCode.ITEM_NOT_OWNED) purchases.remove(token);
            report();
        }));
    }

    private void ask(String id) {
        ProductDetails product = details.get(id);
        Activity activity = SDLActivity.mSingleton;
        if (product == null || activity == null || !buying.isEmpty()) return;
        problem = "";
        BillingFlowParams.ProductDetailsParams.Builder what = BillingFlowParams.ProductDetailsParams.newBuilder().setProductDetails(product);
        String offer = offerOf(product);
        if (offer != null) what.setOfferToken(offer);
        List<BillingFlowParams.ProductDetailsParams> list = new ArrayList<>();
        list.add(what.build());
        BillingResult result = client.launchBillingFlow(activity, BillingFlowParams.newBuilder().setProductDetailsParamsList(list).build());
        if (result.getResponseCode() == BillingResponseCode.OK) buying = id; else problem = said(result);
        report();
    }

    /** The plan at its plain price: an offer such as a free week has an id. */
    private static ProductDetails.SubscriptionOfferDetails planOf(ProductDetails product) {
        List<ProductDetails.SubscriptionOfferDetails> plans = product.getSubscriptionOfferDetails();
        if (plans == null || plans.isEmpty()) return null;
        for (ProductDetails.SubscriptionOfferDetails plan : plans) if (plan.getOfferId() == null) return plan;
        return plans.get(0);
    }

    private static String offerOf(ProductDetails product) {
        ProductDetails.SubscriptionOfferDetails plan = planOf(product);
        if (plan != null) return plan.getOfferToken();
        ProductDetails.OneTimePurchaseOfferDetails price = product.getOneTimePurchaseOfferDetails();
        return price != null ? price.getOfferToken() : null;
    }

    private void report() {
        try {
            JSONArray products = new JSONArray(), owned = new JSONArray(), waiting = new JSONArray(), pending = new JSONArray();
            for (String id : wanted.keySet()) {
                ProductDetails product = details.get(id);
                if (product == null) continue;
                String price = "", period = "";
                ProductDetails.SubscriptionOfferDetails plan = planOf(product);
                if (plan != null) {
                    List<ProductDetails.PricingPhase> phases = plan.getPricingPhases().getPricingPhaseList();
                    price = phases.get(phases.size() - 1).getFormattedPrice();
                    period = phases.get(phases.size() - 1).getBillingPeriod();
                } else if (product.getOneTimePurchaseOfferDetails() != null) {
                    price = product.getOneTimePurchaseOfferDetails().getFormattedPrice();
                }
                products.put(new JSONObject().put("id", id).put("title", product.getName()).put("description", product.getDescription())
                    .put("price", price).put("period", period));
            }
            for (Purchase purchase : purchases.values()) {
                if (used.contains(purchase.getPurchaseToken())) continue;
                for (String id : purchase.getProducts()) {
                    if (purchase.getPurchaseState() == Purchase.PurchaseState.PENDING) { pending.put(id); continue; }
                    if (purchase.getPurchaseState() != Purchase.PurchaseState.PURCHASED || purchase.isSuspended()) continue;
                    (consumed(purchase) ? waiting : owned).put(new JSONObject().put("id", purchase.getPurchaseToken()).put("product", id)
                        .put("proof", purchase.getPurchaseToken()).put("count", purchase.getQuantity()));
                }
            }
            nativeTell(new JSONObject().put("status", status).put("why", why).put("products", products).put("owned", owned).put("waiting", waiting)
                .put("pending", pending).put("buying", buying).put("problem", problem)
                .put("page", "https://play.google.com/store/account/subscriptions").toString().getBytes(StandardCharsets.UTF_8));
        } catch (JSONException impossible) {
            throw new IllegalStateException(impossible);
        }
    }
}
