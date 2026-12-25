import android.content.Context;
import android.os.BatteryManager;

class Power {
    static int level(Context context) {
        int level = context.getSystemService(BatteryManager.class).getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY);
        return level < 0 || level > 100 ? -1 : level;
    }
}
