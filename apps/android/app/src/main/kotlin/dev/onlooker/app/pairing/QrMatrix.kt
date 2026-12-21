package dev.onlooker.app.pairing

import com.google.zxing.WriterException
import com.google.zxing.qrcode.decoder.ErrorCorrectionLevel
import com.google.zxing.qrcode.encoder.Encoder

/**
 * A QR code as its grid of modules, without the quiet zone, so it can be
 * drawn at an exact physical size. Error correction level M (PROTOCOL.md,
 * "The pairing QR").
 */
class QrMatrix private constructor(val size: Int, private val dark: BooleanArray) {
    operator fun get(row: Int, column: Int): Boolean = dark[row * size + column]

    companion object {
        /** Null if the text does not fit in a QR code. */
        fun of(text: String): QrMatrix? {
            val matrix = try {
                Encoder.encode(text, ErrorCorrectionLevel.M).matrix
            } catch (e: WriterException) {
                return null
            }
            if (matrix.width != matrix.height) return null
            val size = matrix.width
            return QrMatrix(size, BooleanArray(size * size) { matrix.get(it % size, it / size).toInt() == 1 })
        }
    }
}
