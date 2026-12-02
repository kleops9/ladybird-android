/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.BitmapRegionDecoder
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import android.os.Build
import android.os.Bundle
import android.os.CancellationSignal
import android.os.Handler
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.print.PageRange
import android.print.PrintAttributes
import android.print.PrintDocumentAdapter
import android.print.PrintDocumentInfo
import android.print.pdf.PrintedPdfDocument
import java.io.File
import java.io.FileOutputStream
import kotlin.math.ceil
import kotlin.math.max
import kotlin.math.min

/**
 * Prints a picture of a whole page, as Android's printers and its "Save as PDF" take it: the picture is as wide as the
 * paper allows and runs on over as many sheets as it needs. The text is part of the picture, so it can't be selected.
 * The file of the picture is deleted once the printing is done.
 */
class PagePrintAdapter(private val context: Context, private val picture: File, private val name: String) : PrintDocumentAdapter() {
    private val main = Handler(Looper.getMainLooper())
    private var attributes: PrintAttributes? = null
    private val pictureWidth: Int
    private val pictureHeight: Int

    init {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(picture.path, bounds)
        pictureWidth = bounds.outWidth
        pictureHeight = bounds.outHeight
    }

    /** The part of the sheet that's printed on, in points, and how many sheets the picture takes. */
    private class Layout(val contentWidth: Float, val contentHeight: Float, val pageCount: Int, val sliceHeight: Int)

    private fun layout(attributes: PrintAttributes): Layout? {
        val media = attributes.mediaSize ?: return null
        val margins = attributes.minMargins ?: PrintAttributes.Margins.NO_MARGINS
        fun points(mils: Int) = mils * 72f / 1000f
        val width = points(media.widthMils) - points(margins.leftMils) - points(margins.rightMils)
        val height = points(media.heightMils) - points(margins.topMils) - points(margins.bottomMils)
        if (width <= 0 || height <= 0 || pictureWidth <= 0 || pictureHeight <= 0)
            return null
        // How much of the picture's height fits on a sheet, at the scale that fits its width.
        val sliceHeight = max(1, (height * pictureWidth / width).toInt())
        return Layout(width, height, ceil(pictureHeight.toFloat() / sliceHeight).toInt(), sliceHeight)
    }

    override fun onLayout(oldAttributes: PrintAttributes?, newAttributes: PrintAttributes, cancellationSignal: CancellationSignal?,
        callback: LayoutResultCallback, extras: Bundle?) {
        if (cancellationSignal?.isCanceled == true) {
            callback.onLayoutCancelled()
            return
        }
        attributes = newAttributes
        val layout = layout(newAttributes)
        if (layout == null) {
            callback.onLayoutFailed("The page couldn't be laid out on this paper")
            return
        }
        val fileName = name.replace(Regex("[\\\\/:*?\"<>|]"), " ").trim().take(80).ifEmpty { "Page" } + ".pdf"
        val info = PrintDocumentInfo.Builder(fileName)
            .setContentType(PrintDocumentInfo.CONTENT_TYPE_DOCUMENT)
            .setPageCount(layout.pageCount)
            .build()
        callback.onLayoutFinished(info, oldAttributes != newAttributes)
    }

    override fun onWrite(pages: Array<out PageRange>, destination: ParcelFileDescriptor, cancellationSignal: CancellationSignal?, callback: WriteResultCallback) {
        val attributes = attributes ?: run {
            callback.onWriteFailed("The page wasn't laid out")
            return
        }
        // Decoding and drawing many sheets takes a while, which the main thread mustn't wait for.
        Thread {
            val result = runCatching { write(attributes, pages, destination, cancellationSignal) }
            main.post {
                when {
                    cancellationSignal?.isCanceled == true -> callback.onWriteCancelled()
                    result.isSuccess -> callback.onWriteFinished(result.getOrThrow())
                    else -> callback.onWriteFailed(result.exceptionOrNull()?.message)
                }
            }
        }.start()
    }

    private fun write(attributes: PrintAttributes, pages: Array<out PageRange>, destination: ParcelFileDescriptor, cancellationSignal: CancellationSignal?): Array<PageRange> {
        val layout = layout(attributes) ?: error("The page couldn't be laid out on this paper")
        val wanted = (0 until layout.pageCount).filter { page -> pages.any { it == PageRange.ALL_PAGES || page in it.start..it.end } }
        val decoder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) BitmapRegionDecoder.newInstance(picture.path)
            else @Suppress("DEPRECATION") BitmapRegionDecoder.newInstance(picture.path, false)
        // About 200 dots per inch, which keeps text sharp without a large file.
        var sampleSize = 1
        while (pictureWidth / (sampleSize * 2) >= layout.contentWidth * 2.8f)
            sampleSize *= 2
        val options = BitmapFactory.Options().apply { inSampleSize = sampleSize }
        val paint = Paint(Paint.FILTER_BITMAP_FLAG)
        val document = PrintedPdfDocument(context, attributes)
        try {
            for (index in wanted) {
                if (cancellationSignal?.isCanceled == true)
                    return emptyArray()
                val top = index * layout.sliceHeight
                val bottom = min(pictureHeight, top + layout.sliceHeight)
                val page = document.startPage(index)
                val canvas = page.canvas
                val content = page.info.contentRect
                canvas.drawColor(Color.WHITE)
                decoder.decodeRegion(Rect(0, top, pictureWidth, bottom), options)?.let { slice ->
                    val scale = content.width().toFloat() / pictureWidth
                    canvas.drawBitmap(slice, null, RectF(content.left.toFloat(), content.top.toFloat(),
                        content.left + content.width().toFloat(), content.top + (bottom - top) * scale), paint)
                    slice.recycle()
                }
                document.finishPage(page)
            }
            FileOutputStream(destination.fileDescriptor).use { document.writeTo(it) }
        } finally {
            document.close()
            decoder.recycle()
        }
        // Sheets are numbered in the document as they were written.
        return if (wanted.size == layout.pageCount) arrayOf(PageRange.ALL_PAGES) else wanted.map { PageRange(it, it) }.toTypedArray()
    }

    override fun onFinish() {
        picture.delete()
    }
}
