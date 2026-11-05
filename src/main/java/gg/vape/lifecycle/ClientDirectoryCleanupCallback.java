package gg.vape.lifecycle;

import java.io.File;

public class ClientDirectoryCleanupCallback
implements ClientLifecycleCallback {
    @Override
    public void log(String message) {
    }

    public ClientDirectoryCleanupCallback() {
        String appDataDirectory = System.getenv("APPDATA");
        if (appDataDirectory == null || appDataDirectory.isEmpty()) {
            appDataDirectory = System.getProperty("user.home");
        }
        String clientDirectoryPath = appDataDirectory + File.separator + ".vapeclient";
        File clientDirectory = new File(clientDirectoryPath);
        File[] children = clientDirectory.listFiles();
        if (children != null) {
            for (File child : children) {
                if (child.getName().equals("cache")) continue;
                child.delete();
            }
        }
    }


    @Override
    public void close() {
    }
}

