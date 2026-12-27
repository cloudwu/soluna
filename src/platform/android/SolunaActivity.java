package org.soluna;

import android.app.ActivityManager;
import android.app.NativeActivity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.net.Uri;
import android.util.Log;

import java.nio.charset.StandardCharsets;

public final class SolunaActivity extends NativeActivity {
	static {
		System.loadLibrary("soluna_android");
	}

	private String taskTitle;
	private Bitmap taskIcon;

	public void openUrl(byte[] url) {
		runOnUiThread(() -> {
			try {
				startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(new String(url, StandardCharsets.UTF_8))));
			} catch (ActivityNotFoundException | android.os.FileUriExposedException | SecurityException e) {
				Log.w("Soluna", "Could not open URL: " + e.getClass().getSimpleName());
			}
		});
	}

	@SuppressWarnings("deprecation")
	private void updateTaskDescription() {
		setTaskDescription(new ActivityManager.TaskDescription(taskTitle, taskIcon, 0));
	}

	public void setTaskTitle(byte[] title) {
		runOnUiThread(() -> {
			taskTitle = new String(title, StandardCharsets.UTF_8);
			setTitle(taskTitle);
			updateTaskDescription();
		});
	}

	public void setTaskIcon(byte[] rgba, int width, int height) {
		runOnUiThread(() -> {
			int[] pixels = new int[width * height];
			for (int i = 0, p = 0; i < pixels.length; ++i, p += 4) {
				pixels[i] = Color.argb(rgba[p + 3] & 255, rgba[p] & 255, rgba[p + 1] & 255, rgba[p + 2] & 255);
			}
			taskIcon = Bitmap.createBitmap(pixels, width, height, Bitmap.Config.ARGB_8888);
			updateTaskDescription();
		});
	}
}
