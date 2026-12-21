package dev.onlooker.app.media

import android.content.ClipData
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.media.MediaMetadataRetriever
import android.os.Environment
import android.provider.MediaStore
import android.util.Log
import androidx.core.content.FileProvider
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.max

/** One photo or video of the library. `date` is when it was taken, milliseconds since 1970. */
class MediaItem(val file: File, val isVideo: Boolean, val date: Long)

/**
 * The photos and videos the app has taken. They are the files of one
 * folder and nothing else: a file's name says when it was taken, its
 * ending says what it is.
 *
 * `list`, `thumbnail`, `delete` and `saveToGallery` read or write the disk:
 * call them off the main thread.
 */
class MediaLibrary(context: Context) {
    /** The app's own folder on the shared storage, or inside the app if the phone gives none. */
    val folder: File = (context.getExternalFilesDir(FOLDER) ?: File(context.filesDir, FOLDER)).apply { mkdirs() }

    fun newPhotoFile(): File = File(folder, name() + PHOTO_ENDING)

    fun newVideoFile(): File = File(folder, name() + VIDEO_ENDING)

    /** Everything in the library, the newest first. Files with nothing in them yet are left out. */
    fun list(): List<MediaItem> =
        (folder.listFiles() ?: emptyArray())
            .filter { it.isFile && it.length() > 0 && (it.name.endsWith(PHOTO_ENDING) || it.name.endsWith(VIDEO_ENDING)) }
            .map { MediaItem(it, it.name.endsWith(VIDEO_ENDING), taken(it)) }
            .sortedByDescending { it.date }

    fun delete(item: MediaItem): Boolean = item.file.delete()

    /**
     * A small picture of the item, its longer side `size` pixels at most:
     * the photo itself, or the video's first picture. Null if the file
     * cannot be read. Nothing is kept on the disk.
     */
    fun thumbnail(item: MediaItem, size: Int): Bitmap? =
        try {
            if (item.isVideo) videoThumbnail(item.file, size) else photoThumbnail(item.file, size)
        } catch (e: Exception) {
            Log.w(TAG, "no thumbnail for ${item.file.name}", e)
            null
        }

    /**
     * Copies the item into the phone's gallery, under Pictures/Onlooker or
     * Movies/Onlooker. The library keeps its own. False if the copy failed.
     */
    fun saveToGallery(context: Context, item: MediaItem): Boolean {
        val resolver = context.contentResolver
        val volume = MediaStore.VOLUME_EXTERNAL_PRIMARY
        val collection =
            if (item.isVideo) MediaStore.Video.Media.getContentUri(volume) else MediaStore.Images.Media.getContentUri(volume)
        val place = (if (item.isVideo) Environment.DIRECTORY_MOVIES else Environment.DIRECTORY_PICTURES) + "/" + GALLERY_FOLDER
        val uri = (try {
            resolver.insert(collection, ContentValues().apply {
                put(MediaStore.MediaColumns.DISPLAY_NAME, item.file.name)
                put(MediaStore.MediaColumns.MIME_TYPE, mime(item))
                put(MediaStore.MediaColumns.RELATIVE_PATH, place)
                put(MediaStore.MediaColumns.DATE_TAKEN, item.date)
                // Hidden from other apps until the copy is whole.
                put(MediaStore.MediaColumns.IS_PENDING, 1)
            })
        } catch (e: Exception) {
            Log.w(TAG, "the gallery did not take ${item.file.name}", e)
            null
        }) ?: return false
        return try {
            val out = checkNotNull(resolver.openOutputStream(uri)) { "the gallery gave no place to write" }
            out.use { to -> item.file.inputStream().use { it.copyTo(to) } }
            resolver.update(uri, ContentValues().apply { put(MediaStore.MediaColumns.IS_PENDING, 0) }, null, null)
            true
        } catch (e: Exception) {
            Log.w(TAG, "the copy to the gallery failed for ${item.file.name}", e)
            try {
                resolver.delete(uri, null, null)
            } catch (ignored: Exception) {
            }
            false
        }
    }

    /** An intent that offers the item to other apps, with the system's list to choose from. */
    fun shareIntent(context: Context, item: MediaItem): Intent {
        val uri = FileProvider.getUriForFile(context, context.packageName + AUTHORITY_ENDING, item.file)
        val send = Intent(Intent.ACTION_SEND).apply {
            type = mime(item)
            putExtra(Intent.EXTRA_STREAM, uri)
            // The permission to read travels with the clip data.
            clipData = ClipData.newRawUri(item.file.name, uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        return Intent.createChooser(send, null)
    }

    private fun mime(item: MediaItem): String = if (item.isVideo) VIDEO_TYPE else PHOTO_TYPE

    private fun name(): String = PREFIX + stamp().format(Date())

    /** The time in the file's name, or the file's own date if the name has none. */
    private fun taken(file: File): Long =
        (try {
            stamp().parse(file.name.removePrefix(PREFIX).substringBeforeLast('.'))?.time
        } catch (e: Exception) {
            null
        }) ?: file.lastModified()

    // SimpleDateFormat is not safe to share between threads: one for each use.
    private fun stamp() = SimpleDateFormat(STAMP, Locale.US)

    private fun photoThumbnail(file: File, size: Int): Bitmap? {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.path, bounds)
        val longer = max(bounds.outWidth, bounds.outHeight)
        if (longer <= 0 || size <= 0) return null
        // The decoder halves the picture as often as leaves it no smaller than asked.
        var sample = 1
        while (longer / (sample * 2) >= size) sample *= 2
        val decoded = BitmapFactory.decodeFile(file.path, BitmapFactory.Options().apply { inSampleSize = sample })
            ?: return null
        return fit(decoded, size)
    }

    private fun videoThumbnail(file: File, size: Int): Bitmap? {
        val retriever = MediaMetadataRetriever()
        try {
            retriever.setDataSource(file.path)
            val frame = retriever.getScaledFrameAtTime(0, MediaMetadataRetriever.OPTION_CLOSEST_SYNC, size, size)
                ?: return null
            return fit(frame, size)
        } finally {
            retriever.release()
        }
    }

    /** Scales a picture down so that its longer side is `size`; a smaller one stays. */
    private fun fit(picture: Bitmap, size: Int): Bitmap {
        val longer = max(picture.width, picture.height)
        if (longer <= size) return picture
        val scaled = Bitmap.createScaledBitmap(
            picture, max(1, picture.width * size / longer), max(1, picture.height * size / longer), true,
        )
        if (scaled !== picture) picture.recycle()
        return scaled
    }

    private companion object {
        const val TAG = "MediaLibrary"

        /** The library's folder. res/xml/file_paths.xml names the same one. */
        const val FOLDER = "Media"

        /** The folder under Pictures and Movies that gallery copies go to. */
        const val GALLERY_FOLDER = "Onlooker"

        const val PREFIX = "Onlooker-"

        /** To the millisecond, so two photos taken one after the other get two names. */
        const val STAMP = "yyyyMMdd-HHmmss-SSS"

        const val PHOTO_ENDING = ".jpg"
        const val VIDEO_ENDING = ".mp4"
        const val PHOTO_TYPE = "image/jpeg"
        const val VIDEO_TYPE = "video/mp4"

        /** Added to the app's package name: the FileProvider's authority in the manifest. */
        const val AUTHORITY_ENDING = ".files"
    }
}
