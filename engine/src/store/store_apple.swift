// The App Store on iOS, with StoreKit 2. StoreKit checks the signature of each purchase on the device, and
// everything here ignores one that does not pass.
import Foundation
import StoreKit
import UIKit

@_silgen_name("kui_store_tell") private func tell(_ json: UnsafePointer<CChar>)

private actor Shop {
    static let shared = Shop()
    private var wanted: [String] = []
    private var consumed: Set<String> = []
    private var products: [Product] = []
    private var pending: Set<String> = []
    // What the person paid for and the app has not handed over. StoreKit may list one of these only once.
    private var held: [UInt64: (transaction: Transaction, proof: String)] = [:]
    private var buying = "", problem = "", status = "loading", why = ""
    private var listeners: [Task<Void, Never>] = []
    private var turn = 0
    private var again: Task<Void, Never>?

    func open(_ list: String) async {
        wanted = []
        consumed = []
        for line in list.split(separator: "\n") {
            let id = String(line.dropFirst(2))
            wanted.append(id)
            if line.hasPrefix("c") { consumed.insert(id) }
        }
        if listeners.isEmpty {
            // Purchases of another device, renewals, refunds and answers of a parent arrive here.
            listeners.append(Task.detached {
                for await change in Transaction.updates {
                    await Shop.shared.take(change)
                    await Shop.shared.report()
                }
            })
            // The end of a subscription makes no transaction. It shows here or when the app comes back.
            listeners.append(Task.detached {
                for await _ in Product.SubscriptionInfo.Status.updates { await Shop.shared.report() }
            })
            listeners.append(Task.detached {
                for await _ in NotificationCenter.default.notifications(named: UIApplication.didBecomeActiveNotification) { await Shop.shared.report() }
            })
        }
        for await result in Transaction.unfinished { await take(result) }
        await load()
    }

    private func load() async {
        status = "loading"
        await report()
        do {
            let found = try await Product.products(for: wanted)
            products = wanted.compactMap { id in found.first { $0.id == id } }
            status = products.isEmpty ? "failed" : "ready"
            why = products.isEmpty ? "The App Store knows none of these products" : ""
        } catch {
            status = "failed"
            why = error.localizedDescription
        }
        await report()
    }

    /// The store keeps what belongs to a person, so only what is used up waits for the app.
    func take(_ result: VerificationResult<Transaction>) async {
        guard case .verified(let transaction) = result else { return }
        pending.remove(transaction.productID)
        if transaction.productType != .consumable {
            await transaction.finish()
        } else {
            held[transaction.id] = transaction.revocationDate == nil ? (transaction, result.jwsRepresentation) : nil
        }
    }

    func buy(_ id: String) async {
        guard buying.isEmpty, let product = products.first(where: { $0.id == id }) else { return }
        buying = id
        problem = ""
        await report()
        do {
            switch try await Self.ask(product) {
            case .success(let result):
                await take(result)
                if case .unverified = result { problem = "The App Store's answer could not be checked" }
            case .pending: pending.insert(id)
            case .userCancelled: break
            @unknown default: break
            }
        } catch {
            problem = error.localizedDescription
        }
        buying = ""
        await report()
    }

    @MainActor private static func ask(_ product: Product) async throws -> Product.PurchaseResult {
        let scenes = UIApplication.shared.connectedScenes
        if #available(iOS 17.0, *), let scene = scenes.first(where: { $0.activationState == .foregroundActive }) ?? scenes.first {
            return try await product.purchase(confirmIn: scene)
        }
        return try await product.purchase()
    }

    func finish(_ id: String) async {
        guard let number = UInt64(id), let one = held.removeValue(forKey: number) else { return }
        await one.transaction.finish()
        await report()
    }

    func restore() async {
        problem = ""
        do { try await AppStore.sync() } catch StoreKitError.userCancelled {} catch { problem = error.localizedDescription }
        if products.isEmpty { await load() } else { await report() }
    }

    private static func period(_ product: Product) -> String {
        guard let period = product.subscription?.subscriptionPeriod else { return "" }
        switch period.unit {
        case .day: return "P\(period.value)D"
        case .week: return "P\(period.value)W"
        case .month: return "P\(period.value)M"
        case .year: return "P\(period.value)Y"
        @unknown default: return ""
        }
    }

    func report() async {
        turn += 1
        let mine = turn
        var owned: [[String: Any]] = []
        var ends: Date?
        func purchase(_ transaction: Transaction, _ proof: String) -> [String: Any] {
            ["id": String(transaction.id), "product": transaction.productID, "proof": proof, "count": transaction.purchasedQuantity]
        }
        for await result in Transaction.currentEntitlements {
            guard case .verified(let transaction) = result, !consumed.contains(transaction.productID) else { continue }
            owned.append(purchase(transaction, result.jwsRepresentation))
            if let end = transaction.expirationDate, end > Date(), end < ends ?? .distantFuture { ends = end }
        }
        // Another report began while this one waited for the store, and it knows more.
        if mine != turn { return }
        // StoreKit's news of an end can come before its own list knows, so look again when one is due.
        again?.cancel()
        again = ends.map { end in
            Task {
                try? await Task.sleep(nanoseconds: UInt64((min(end.timeIntervalSinceNow, 86_400) + 1) * 1_000_000_000))
                if !Task.isCancelled { await report() }
            }
        }
        let waiting = held.values.sorted { $0.transaction.id < $1.transaction.id }.map { purchase($0.transaction, $0.proof) }
        let list = products.map { product in
            ["id": product.id, "title": product.displayName, "description": product.description,
             "price": product.displayPrice, "period": Self.period(product)]
        }
        let state: [String: Any] = ["status": status, "why": why, "products": list, "owned": owned, "waiting": waiting,
                                    "pending": pending.sorted(), "buying": buying, "problem": problem,
                                    "page": "https://apps.apple.com/account/subscriptions"]
        guard let data = try? JSONSerialization.data(withJSONObject: state), let text = String(data: data, encoding: .utf8) else { return }
        text.withCString { tell($0) }
    }
}

@_cdecl("kui_store_system_open") public func storeOpen(_ products: UnsafePointer<CChar>) -> Bool {
    let list = String(cString: products)
    Task { await Shop.shared.open(list) }
    return true
}

@_cdecl("kui_store_system_buy") public func storeBuy(_ product: UnsafePointer<CChar>) {
    let id = String(cString: product)
    Task { await Shop.shared.buy(id) }
}

@_cdecl("kui_store_system_finish") public func storeFinish(_ purchase: UnsafePointer<CChar>) {
    let id = String(cString: purchase)
    Task { await Shop.shared.finish(id) }
}

@_cdecl("kui_store_system_restore") public func storeRestore() {
    Task { await Shop.shared.restore() }
}
