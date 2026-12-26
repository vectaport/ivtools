/*
 * Copyright (c) 1991 Stanford University
 * Copyright (c) 1991 Silicon Graphics, Inc.
 *
 * Permission to use, copy, modify, distribute, and sell this software and 
 * its documentation for any purpose is hereby granted without fee, provided
 * that (i) the above copyright notices and this permission notice appear in
 * all copies of the software and related documentation, and (ii) the names of
 * Stanford and Silicon Graphics may not be used in any advertising or
 * publicity relating to the software without the specific, prior written
 * permission of Stanford and Silicon Graphics.
 * 
 * THE SOFTWARE IS PROVIDED "AS-IS" AND WITHOUT WARRANTY OF ANY KIND, 
 * EXPRESS, IMPLIED OR OTHERWISE, INCLUDING WITHOUT LIMITATION, ANY 
 * WARRANTY OF MERCHANTABILITY OR FITNESS FOR A PARTICULAR PURPOSE.  
 *
 * IN NO EVENT SHALL STANFORD OR SILICON GRAPHICS BE LIABLE FOR
 * ANY SPECIAL, INCIDENTAL, INDIRECT OR CONSEQUENTIAL DAMAGES OF ANY KIND,
 * OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
 * WHETHER OR NOT ADVISED OF THE POSSIBILITY OF DAMAGE, AND ON ANY THEORY OF 
 * LIABILITY, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE 
 * OF THIS SOFTWARE.
 */

#include <InterViews/color.h>
#include <InterViews/raster.h>
#include <InterViews/tiff.h>
#ifdef EXTERN_TIFF
#include <tiffio.h>
#else
#include <TIFF/tiffio.h>
#endif
#include <stdlib.h>

#if defined(howmany)
#undef howmany
#endif
#define	howmany(x, y)	(((x)+((y)-1))/(y))

typedef	unsigned char u_char;
typedef	unsigned short u_short;
typedef	unsigned int u_int;
typedef unsigned char RGBvalue;

class TIFFRasterImpl;

typedef void (TIFFRasterImpl::*tileContigRoutineIv)(
    uint32_t*, const u_char*, const RGBvalue*, uint32_t, uint32_t, int, int
);

typedef void (TIFFRasterImpl::*tileSeparateRoutineIv)(
    uint32_t*, const u_char*, const u_char*, const u_char*,
    const RGBvalue*, uint32_t, uint32_t, int, int
);

class TIFFRasterImpl {
private:
    friend class TIFFRaster;

    TIFF*	tif_;
    uint32_t*	raster_;		/* packed image data */
    u_short	bitspersample_;
    u_short	samplesperpixel_;
    u_short	photometric_;
    u_short	orientation_;
    u_short*	redcmap_;		/* colormap for pallete images */
    u_short*	greencmap_;
    u_short*	bluecmap_;

    uint32_t**	BWmap_;			/* B&W mapping table */
    uint32_t**	PALmap_;		/* palette image mapping table */

    TIFFRasterImpl();
    ~TIFFRasterImpl();

    Raster* load(const char* filename);

    boolean gt(uint32_t w, uint32_t h);
    boolean gtTileContig(const RGBvalue* Map, uint32_t h, uint32_t w);
    boolean gtTileSeparate(const RGBvalue* Map, uint32_t h, uint32_t w);
    boolean gtStripContig(const RGBvalue* Map, uint32_t h, uint32_t w);
    boolean gtStripSeparate(const RGBvalue* Map, uint32_t h, uint32_t w);

    uint32_t setorientation(uint32_t h);
    boolean makebwmap(RGBvalue* Map);
    boolean makecmap(
	const u_short* rmap, const u_short* gmap, const u_short* bmap
    );

    void put8bitcmaptile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void put4bitcmaptile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void put2bitcmaptile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void put1bitcmaptile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void put1bitbwtile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void put2bitbwtile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void put4bitbwtile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void putRGBgreytile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void putRGBcontig8bittile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void putRGBcontig16bittile(
	uint32_t* dest, const u_char* src, const RGBvalue* Map,
	uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void putRGBseparate8bittile(
	uint32_t* dest,
	const u_char* red, const u_char* green, const u_char* blue,
	const RGBvalue* Map, uint32_t w, uint32_t h, int fromskew, int toskew
    );
    void putRGBseparate16bittile(
	uint32_t* dest,
	const u_char* red, const u_char* green, const u_char* blue,
	const RGBvalue* Map, uint32_t w, uint32_t h, int fromskew, int toskew
    );

    tileContigRoutineIv pickTileContigCase(const RGBvalue* Map);
    tileSeparateRoutineIv pickTileSeparateCase(const RGBvalue* Map);
};

TIFFRasterImpl::TIFFRasterImpl() {}
TIFFRasterImpl::~TIFFRasterImpl() {}

Raster* TIFFRaster::load(const char* filename, boolean) {
    TIFFRasterImpl impl;
    return impl.load(filename);
}

Raster* TIFFRasterImpl::load(const char* filename) {
    tif_ = TIFFOpen(filename, "r");
    if (tif_ == nil) {
	return nil;
    }
    if (!TIFFGetField(tif_, TIFFTAG_BITSPERSAMPLE, &bitspersample_)) {
	bitspersample_ = 1;
    }
    switch (bitspersample_) {
    case 1: case 2: case 4:
    case 8: case 16:
	break;
    default:
	TIFFClose(tif_);
	return nil;
    }
    if (!TIFFGetField(tif_, TIFFTAG_SAMPLESPERPIXEL, &samplesperpixel_)) {
	samplesperpixel_ = 1;
    }
    switch (samplesperpixel_) {
    case 1: case 3: case 4:
	break;
    default:
	TIFFClose(tif_);
	return nil;
    }
    uint32_t width;
    TIFFGetField(tif_, TIFFTAG_IMAGEWIDTH, &width);
    uint32_t height;
    TIFFGetField(tif_, TIFFTAG_IMAGELENGTH, &height);
    if (!TIFFGetField(tif_, TIFFTAG_PHOTOMETRIC, &photometric_)) {
	switch (samplesperpixel_) {
	case 1:
	    photometric_ = PHOTOMETRIC_MINISBLACK;
	    break;
	case 3: case 4:
	    photometric_ = PHOTOMETRIC_RGB;
	    break;
	default:
	    TIFFClose(tif_);
	    return nil;
	}
    }
    /* pixel offsets are computed in 32 bits */
    if (width == 0 || height == 0 || width > 0x7fffffff / height) {
	TIFFError(TIFFFileName(tif_), "Bad image size");
	TIFFClose(tif_);
	return nil;
    }
    Raster* r = nil;
    raster_ = new uint32_t[width * height];
    BWmap_ = nil;
    PALmap_ = nil;
    if (raster_ != nil && gt(width, height)) {
	/* create raster_ from packed image data */
	r = new Raster(width, height);
	for (long i = height - 1; i >= 0; i--) {
	    const uint32_t* c = raster_ + i*width;
	    /* should use a lookup table here */
	    for (uint32_t j = 0; j < width; j++) {
		r->poke(
		    j, i,
		    ColorIntensity(float(*c & 0xff) / float(0xff)),
		    ColorIntensity(float((*c >> 8) & 0xff) / float(0xff)),
		    ColorIntensity(float((*c >> 16) & 0xff) / float(0xff)),
		    1.0
		);
		c++;
	    }
	}
    }
    TIFFClose(tif_);
    delete [] raster_;
    free(BWmap_);
    free(PALmap_);
    return r;
}

static int checkcmap(
    int n, const u_short* r, const u_short* g, const u_short* b
) {
    while (n-- > 0) {
	if (*r++ >= 256 || *g++ >= 256 || *b++ >= 256) {
	    return 16;
	}
    }
    return 8;
}

boolean TIFFRasterImpl::gt(uint32_t w, uint32_t h) {
    u_short minsamplevalue;
    u_short maxsamplevalue;
    u_short planarconfig;
    RGBvalue* Map = nil;

    if (!TIFFGetField(tif_, TIFFTAG_MINSAMPLEVALUE, &minsamplevalue)) {
	minsamplevalue = 0;
    }
    if (!TIFFGetField(tif_, TIFFTAG_MAXSAMPLEVALUE, &maxsamplevalue)) {
	maxsamplevalue = (1<<bitspersample_)-1;
    }
    switch (photometric_) {
    case PHOTOMETRIC_RGB:
	if (minsamplevalue == 0 && maxsamplevalue == 255) {
	    break;
	}
	/* fall thru... */
    case PHOTOMETRIC_MINISBLACK:
    case PHOTOMETRIC_MINISWHITE: {
	int x, range;

	range = maxsamplevalue - minsamplevalue;
	if (range <= 0) {
	    TIFFError(TIFFFileName(tif_), "Bad sample value range");
	    return false;
	}
	/* any sample can index the map, whatever range the file claims */
	int nvalues = 1 << bitspersample_;
	if (nvalues <= range) {
	    nvalues = range + 1;
	}
	Map = new RGBvalue[nvalues];
	if (Map == nil) {
	    TIFFError(
		TIFFFileName(tif_),
		"No space for photometric conversion table"
	    );
	    return false;
	}
	if (photometric_ == PHOTOMETRIC_MINISWHITE) {
	    for (x = 0; x <= range; x++) {
		Map[x] = ((range - x) * 255) / range;
	    }
	} else {
	    for (x = 0; x <= range; x++) {
		Map[x] = (x * 255) / range;
	    }
	}
	for (; x < nvalues; x++) {
	    Map[x] = Map[range];
	}
	if (photometric_ != PHOTOMETRIC_RGB && bitspersample_ != 8) {
	    /*
	     * Use photometric mapping table to construct
	     * unpacking tables for samples < 8 bits.
	     */
	    if (!makebwmap(Map)) {
		return false;
	    }
	    delete [] Map;			/* no longer need Map, free it */
	    Map = nil;
	}
	break;
    }
    case PHOTOMETRIC_PALETTE:
	if (!TIFFGetField(
	    tif_, TIFFTAG_COLORMAP, &redcmap_, &greencmap_, &bluecmap_)
	) {
	    TIFFError(TIFFFileName(tif_), "Missing required \"Colormap\" tag");
	    return (false);
	}
	/*
	 * Convert 16-bit colormap to 8-bit (unless it looks
	 * like an old-style 8-bit colormap).
	 */
	if (
	    checkcmap(
		1 << bitspersample_, redcmap_, greencmap_, bluecmap_
	    ) == 16
	) {
	    int i;
	    for (i = (1 << bitspersample_) - 1; i >= 0; i--) {
#define	CVT(x)		(((x) * 255) / ((1L<<16)-1))
		redcmap_[i] = (u_short) CVT(redcmap_[i]);
		greencmap_[i] = (u_short) CVT(greencmap_[i]);
		bluecmap_[i] = (u_short) CVT(bluecmap_[i]);
	    }
	}
	if (bitspersample_ <= 8) {
	    /*
	     * Use mapping table and colormap to construct
	     * unpacking tables for samples < 8 bits.
	     */
	    if (!makecmap(redcmap_, greencmap_, bluecmap_)) {
		return false;
	    }
	}
	break;
    }
    TIFFGetField(tif_, TIFFTAG_PLANARCONFIG, &planarconfig);
    boolean e;
    if (planarconfig == PLANARCONFIG_SEPARATE && samplesperpixel_ > 1) {
	e = TIFFIsTiled(tif_) ?
	    gtTileSeparate(Map, h, w) : gtStripSeparate(Map, h, w);
    } else {
	e = TIFFIsTiled(tif_) ? 
	    gtTileContig(Map, h, w) : gtStripContig(Map, h, w);
    }
    delete [] Map;
    return e;
}

uint32_t TIFFRasterImpl::setorientation(uint32_t h) {
    uint32_t y;

    if (!TIFFGetField(tif_, TIFFTAG_ORIENTATION, &orientation_)) {
	orientation_ = ORIENTATION_TOPLEFT;
    }
    switch (orientation_) {
    case ORIENTATION_BOTRIGHT:
    case ORIENTATION_RIGHTBOT:	/* XXX */
    case ORIENTATION_LEFTBOT:	/* XXX */
	TIFFWarning(TIFFFileName(tif_), "using bottom-left orientation");
	orientation_ = ORIENTATION_BOTLEFT;
	/* fall thru... */
    case ORIENTATION_BOTLEFT:
	y = 0;
	break;
    case ORIENTATION_TOPRIGHT:
    case ORIENTATION_RIGHTTOP:	/* XXX */
    case ORIENTATION_LEFTTOP:	/* XXX */
    default:
	TIFFWarning(TIFFFileName(tif_), "using top-left orientation");
	orientation_ = ORIENTATION_TOPLEFT;
	/* fall thru... */
    case ORIENTATION_TOPLEFT:
	y = h-1;
	break;
    }
    return y;
}

/*
 * Bytes in one strip or tile, or 0 if nplanes of them exceed 31 bits.
 */
static uint32_t planebytes(
    uint32_t width, uint32_t rows, uint32_t depth, u_int bits, u_int nplanes
) {
    const uint32_t maxbytes = 0x7fffffff;
    if (width == 0 || rows == 0 || depth == 0 ||
	width > maxbytes || rows > maxbytes
    ) {
	return 0;
    }
    uint64_t n = (uint64_t(width) * bits + 7) / 8;
    if (n > maxbytes / rows) {
	return 0;
    }
    n *= rows;
    if (n > maxbytes / depth) {
	return 0;
    }
    n *= depth;
    return n > maxbytes / nplanes ? 0 : uint32_t(n);
}

/*
 * Get an tile-organized image that has
 *    PlanarConfiguration contiguous if SamplesPerPixel > 1
 * or
 *    SamplesPerPixel == 1
 */    
boolean TIFFRasterImpl::gtTileContig(const RGBvalue* Map, uint32_t h, uint32_t w) {
    uint32_t tw;
    TIFFGetField(tif_, TIFFTAG_TILEWIDTH, &tw);
    uint32_t th;
    TIFFGetField(tif_, TIFFTAG_TILELENGTH, &th);
    uint32_t td = 1;
    TIFFGetField(tif_, TIFFTAG_TILEDEPTH, &td);
    uint32_t tilesize = planebytes(tw, th, td, bitspersample_ * samplesperpixel_, 1);
    if (tilesize == 0 || tilesize != TIFFTileSize(tif_)) {
	TIFFError(TIFFFileName(tif_), "Bad tile size");
	return false;
    }
    u_char* buf = new u_char[tilesize];
    if (buf == nil) {
	TIFFError(TIFFFileName(tif_), "No space for tile buffer");
	return false;
    }
    tileContigRoutineIv put = pickTileContigCase(Map);
    if (put == 0) {
	TIFFError(TIFFFileName(tif_), "Can not handle this kind of image");
	delete [] buf;
	return false;
    }
    uint32_t y = setorientation(h);
    int toskew = (int)(orientation_ == ORIENTATION_TOPLEFT ? -tw+-w : -tw+w);
    for (uint32_t row = 0; row < h; row += th) {
	uint32_t nrow = (row + th > h ? h - row : th);
	for (uint32_t col = 0; col < w; col += tw) {
	    if (TIFFReadTile(tif_, buf, col, row, 0, 0) < 0) {
		break;
	    }
	    if (col + tw > w) {
		/*
		 * Tile is clipped horizontally.  Calculate
		 * visible portion and skewing factors.
		 */
		uint32_t npix = w - col;
		int fromskew = (int)(tw - npix);
		(this->*put)(
		    raster_ + y*w + col, buf, Map,
		    npix, nrow, fromskew, toskew + fromskew
		);
	    } else
		(this->*put)(
		    raster_ + y*w + col, buf, Map, tw, nrow, 0, toskew
		);
	}
	y += (orientation_ == ORIENTATION_TOPLEFT ? -nrow : nrow);
    }
    delete [] buf;
    return true;
}

/*
 * Get an tile-organized image that has
 *     SamplesPerPixel > 1
 *     PlanarConfiguration separated
 * We assume that all such images are RGB.
 */    
boolean TIFFRasterImpl::gtTileSeparate(
    const RGBvalue* Map, uint32_t h, uint32_t w
) {
    uint32_t tw;
    TIFFGetField(tif_, TIFFTAG_TILEWIDTH, &tw);
    uint32_t th;
    TIFFGetField(tif_, TIFFTAG_TILELENGTH, &th);
    uint32_t td = 1;
    TIFFGetField(tif_, TIFFTAG_TILEDEPTH, &td);
    uint32_t tilesize = planebytes(tw, th, td, bitspersample_, 3);
    if (tilesize == 0 || tilesize != TIFFTileSize(tif_)) {
	TIFFError(TIFFFileName(tif_), "Bad tile size");
	return false;
    }
    u_char* buf = new u_char[3*tilesize];
    if (buf == nil) {
	TIFFError(TIFFFileName(tif_), "No space for tile buffer");
	return false;
    }
    u_char* r = buf;
    u_char* g = r + tilesize;
    u_char* b = g + tilesize;
    tileSeparateRoutineIv put = pickTileSeparateCase(Map);
    if (put == 0) {
	TIFFError(TIFFFileName(tif_), "Can not handle this kind of image");
	delete [] buf;
	return false;
    }
    uint32_t y = setorientation(h);
    int toskew = (int)(orientation_ == ORIENTATION_TOPLEFT ? -tw+-w : -tw+w);
    for (uint32_t row = 0; row < h; row += th) {
	uint32_t nrow = (row + th > h ? h - row : th);
	for (uint32_t col = 0; col < w; col += tw) {
	    if (TIFFReadTile(tif_, r, col, row, 0, 0) < 0) {
		break;
	    }
	    if (TIFFReadTile(tif_, g, col, row, 0, 1) < 0) {
		break;
	    }
	    if (TIFFReadTile(tif_, b, col, row, 0, 2) < 0) {
		break;
	    }
	    if (col + tw > w) {
		/*
		 * Tile is clipped horizontally.  Calculate
		 * visible portion and skewing factors.
		 */
		uint32_t npix = w - col;
		int fromskew = (int)(tw - npix);
		(this->*put)(
		    raster_ + y*w + col, r, g, b, Map,
		    npix, nrow, fromskew, toskew + fromskew
		);
	    } else
		(this->*put)(
		    raster_ + y*w + col, r, g, b, Map,
		    tw, nrow, 0, toskew
		);
	}
	y += (orientation_ == ORIENTATION_TOPLEFT ? -nrow : nrow);
    }
    delete [] buf;
    return true;
}

/*
 * Get a strip-organized image that has
 *    PlanarConfiguration contiguous if SamplesPerPixel > 1
 * or
 *    SamplesPerPixel == 1
 */    
boolean TIFFRasterImpl::gtStripContig(
    const RGBvalue* Map, uint32_t h, uint32_t w
) {
    uint32_t rowsperstrip = (uint32_t) -1L;
    TIFFGetField(tif_, TIFFTAG_ROWSPERSTRIP, &rowsperstrip);
    if (rowsperstrip > h) {
	rowsperstrip = h;
    }
    uint32_t stripsize = planebytes(w, rowsperstrip, 1, bitspersample_ * samplesperpixel_, 1);
    if (stripsize == 0 || stripsize != TIFFStripSize(tif_)) {
	TIFFError(TIFFFileName(tif_), "Bad strip size");
	return false;
    }
    u_char* buf = new u_char[stripsize];
    if (buf == nil) {
	TIFFError(TIFFFileName(tif_), "No space for strip buffer");
	return (false);
    }
    tileContigRoutineIv put = pickTileContigCase(Map);
    if (put == 0) {
	TIFFError(TIFFFileName(tif_), "Can not handle this kind of image");
	delete [] buf;
	return false;
    }
    uint32_t y = setorientation(h);
    int toskew = (int)(orientation_ == ORIENTATION_TOPLEFT ? -w + -w : -w + w);
    uint32_t imagewidth;
    TIFFGetField(tif_, TIFFTAG_IMAGEWIDTH, &imagewidth);
    int scanline = TIFFScanlineSize(tif_);
    int fromskew = (int)(w < imagewidth ? imagewidth - w : 0);
    for (uint32_t row = 0; row < h; row += rowsperstrip) {
	u_int nrow = u_int(row + rowsperstrip > h ? h - row : rowsperstrip);
	if (TIFFReadEncodedStrip(
	    tif_, TIFFComputeStrip(tif_, row, 0), buf, nrow*scanline) < 0
	) {
	    break;
	}
	(this->*put)(raster_ + y*w, buf, Map, w, nrow, fromskew, toskew);
	y += (orientation_ == ORIENTATION_TOPLEFT ? -nrow : nrow);
    }
    delete [] buf;
    return true;
}

/*
 * Get a strip-organized image with
 *     SamplesPerPixel > 1
 *     PlanarConfiguration separated
 * We assume that all such images are RGB.
 */
boolean TIFFRasterImpl::gtStripSeparate(
    const RGBvalue* Map, uint32_t h, uint32_t w
) {
    uint32_t rowsperstrip = (uint32_t) -1L;
    TIFFGetField(tif_, TIFFTAG_ROWSPERSTRIP, &rowsperstrip);
    if (rowsperstrip > h) {
	rowsperstrip = h;
    }
    uint32_t stripsize = planebytes(w, rowsperstrip, 1, bitspersample_, 3);
    if (stripsize == 0 || stripsize != TIFFStripSize(tif_)) {
	TIFFError(TIFFFileName(tif_), "Bad strip size");
	return false;
    }
    u_char* buf = new u_char[3*stripsize];
    u_char* r = buf;
    u_char* g = r + stripsize;
    u_char* b = g + stripsize;
    tileSeparateRoutineIv put = pickTileSeparateCase(Map);
    if (put == 0) {
	TIFFError(TIFFFileName(tif_), "Can not handle this kind of image");
	delete [] buf;
	return false;
    }
    uint32_t y = setorientation(h);
    int toskew = (int)(orientation_ == ORIENTATION_TOPLEFT ? -w + -w : -w + w);
    uint32_t imagewidth;
    TIFFGetField(tif_, TIFFTAG_IMAGEWIDTH, &imagewidth);
    int scanline = TIFFScanlineSize(tif_);
    int fromskew = (int)(w < imagewidth ? imagewidth - w : 0);
    for (uint32_t row = 0; row < h; row += rowsperstrip) {
	u_int nrow = u_int(row + rowsperstrip > h ? h - row : rowsperstrip);
	if (TIFFReadEncodedStrip(
	    tif_, TIFFComputeStrip(tif_, row, 0), r, nrow*scanline) < 0
	) {
	    break;
	}
	if (TIFFReadEncodedStrip(
	    tif_, TIFFComputeStrip(tif_, row, 1), g, nrow*scanline) < 0
	) {
	    break;
	}
	if (TIFFReadEncodedStrip(
	    tif_, TIFFComputeStrip(tif_, row, 2), b, nrow*scanline) < 0
	) {
	    break;
	}
	(this->*put)(raster_ + y*w, r, g, b, Map, w, nrow, fromskew, toskew);
	y += (orientation_ == ORIENTATION_TOPLEFT ? -nrow : nrow);
    }
    delete [] buf;
    return true;
}

#define	PACK(r,g,b)	((uint32_t)(r))|(((uint32_t)(g))<<8)|(((uint32_t)(b))<<16)

/*
 * Greyscale images with less than 8 bits/sample are handled
 * with a table to avoid lots of shifts and masks.  The table
 * is setup so that put*bwtile (below) can retrieve 8/bitspersample_
 * pixel values simply by indexing into the table with one
 * number.
 */
boolean TIFFRasterImpl::makebwmap(RGBvalue* Map) {
    int i;
    int nsamples = 8 / bitspersample_;

    BWmap_ = (uint32_t **)malloc(
	256*sizeof (uint32_t *)+(256*nsamples*sizeof(uint32_t))
    );
    if (BWmap_ == nil) {
	TIFFError(TIFFFileName(tif_), "No space for B&W mapping table");
	return false;
    }
    uint32_t* p = (uint32_t*)(BWmap_ + 256);
    for (i = 0; i < 256; i++) {
	BWmap_[i] = p;
	switch (bitspersample_) {
	    RGBvalue c;
#define	GREY(x)	c = Map[x]; *p++ = PACK(c,c,c);
	case 1:
	    GREY(i>>7);
	    GREY((i>>6)&1);
	    GREY((i>>5)&1);
	    GREY((i>>4)&1);
	    GREY((i>>3)&1);
	    GREY((i>>2)&1);
	    GREY((i>>1)&1);
	    GREY(i&1);
	    break;
	case 2:
	    GREY(i>>6);
	    GREY((i>>4)&3);
	    GREY((i>>2)&3);
	    GREY(i&3);
	    break;
	case 4:
	    GREY(i>>4);
	    GREY(i&0xf);
	    break;
	}
#undef	GREY
    }
    return true;
}

/*
 * Palette images with <= 8 bits/sample are handled
 * with a table to avoid lots of shifts and masks.  The table
 * is setup so that put*cmaptile (below) can retrieve 8/bitspersample_
 * pixel values simply by indexing into the table with one
 * number.
 */
boolean TIFFRasterImpl::makecmap(
    const u_short* rmap, const u_short* gmap, const u_short* bmap
) {
    int i;
    int nsamples = 8 / bitspersample_;
    uint32_t *p;

    PALmap_ = (uint32_t **)malloc(
	256*sizeof (uint32_t *)+(256*nsamples*sizeof(uint32_t))
    );
    if (PALmap_ == nil) {
	TIFFError(TIFFFileName(tif_), "No space for Palette mapping table");
	return (false);
    }
    p = (uint32_t *)(PALmap_ + 256);
    for (i = 0; i < 256; i++) {
	PALmap_[i] = p;
#define	CMAP(x)	\
c = x; *p++ = PACK(rmap[c]&0xff, gmap[c]&0xff, bmap[c]&0xff);
	switch (bitspersample_) {
	    RGBvalue c;
	case 1:
	    CMAP(i>>7);
	    CMAP((i>>6)&1);
	    CMAP((i>>5)&1);
	    CMAP((i>>4)&1);
	    CMAP((i>>3)&1);
	    CMAP((i>>2)&1);
	    CMAP((i>>1)&1);
	    CMAP(i&1);
	    break;
	case 2:
	    CMAP(i>>6);
	    CMAP((i>>4)&3);
	    CMAP((i>>2)&3);
	    CMAP(i&3);
	    break;
	case 4:
	    CMAP(i>>4);
	    CMAP(i&0xf);
	    break;
	case 8:
	    CMAP(i);
	    break;
	}
#undef CMAP
    }
    return (true);
}

/*
 * The following routines move decoded data returned
 * from the TIFF library into rasters that are suitable
 * for passing to lrecwrite.  They do the necessary
 * conversions based on whether the drawing mode is RGB
 * colormap and whether or not there is a mapping table.
 *
 * The routines have been created according to the most
 * important cases and optimized.  pickTileContigCase and
 * pickTileSeparateCase analyze the parameters and select
 * the appropriate "put" routine to use.
 */
#define	REPEAT8(op)	REPEAT4(op); REPEAT4(op)
#define	REPEAT4(op)	REPEAT2(op); REPEAT2(op)
#define	REPEAT2(op)	op; op
#define	CASE8(x,op)				\
	switch (x) {				\
	case 7: op; case 6: op; case 5: op;	\
	case 4: op; case 3: op; case 2: op;	\
	case 1: op;				\
	}
#define	CASE4(x,op)	switch (x) { case 3: op; case 2: op; case 1: op; }

#define	UNROLL8(w, op1, op2) {		\
	uint32_t x;			\
	for (x = w; x >= 8; x -= 8) {	\
	    op1;			\
	    REPEAT8(op2);		\
	}				\
	if (x > 0) {			\
	    op1;			\
	    CASE8(x,op2);		\
	}				\
}
#define	UNROLL4(w, op1, op2) {		\
	uint32_t x;			\
	for (x = w; x >= 4; x -= 4) {	\
	    op1;			\
	    REPEAT4(op2);		\
	}				\
	if (x > 0) {			\
	    op1;			\
	    CASE4(x,op2);		\
	}				\
}
#define	UNROLL2(w, op1, op2) {		\
	uint32_t x;			\
	for (x = w; x >= 2; x -= 2) {	\
	    op1;			\
	    REPEAT2(op2);		\
	}				\
	if (x) {			\
	    op1;			\
	    op2;			\
	}				\
}
			
#define	SKEW(r,g,b,skew)	{ r += skew; g += skew; b += skew; }

/*
 * 8-bit palette => RGB
 */
void TIFFRasterImpl::put8bitcmaptile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue*,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    while (h-- > 0) {
	UNROLL8(w,, *cp++ = PALmap_[*pp++][0]);
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * 4-bit palette => RGB
 */
void TIFFRasterImpl::put4bitcmaptile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue*,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t *bw;

    fromskew /= 2;
    while (h-- > 0) {
	UNROLL2(w, bw = PALmap_[*pp++], *cp++ = *bw++);
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * 2-bit palette => RGB
 */
void TIFFRasterImpl::put2bitcmaptile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue*,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t *bw;

    fromskew /= 4;
    while (h-- > 0) {
	UNROLL4(w, bw = PALmap_[*pp++], *cp++ = *bw++);
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * 1-bit palette => RGB
 */
void TIFFRasterImpl::put1bitcmaptile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue*,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t *bw;

    fromskew /= 8;
    while (h-- > 0) {
	UNROLL8(w, bw = PALmap_[*pp++], *cp++ = *bw++);
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * 1-bit bilevel => RGB
 */
void TIFFRasterImpl::put1bitbwtile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue*,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t* bw;

    fromskew /= 8;
    while (h-- > 0) {
	UNROLL8(w, bw = BWmap_[*pp++], *cp++ = *bw++);
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * 2-bit greyscale => RGB
 */
void TIFFRasterImpl::put2bitbwtile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue*,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t* bw;

    fromskew /= 4;
    while (h-- > 0) {
	UNROLL4(w, bw = BWmap_[*pp++], *cp++ = *bw++);
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * 4-bit greyscale => RGB
 */
void TIFFRasterImpl::put4bitbwtile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue*,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t* bw;

    fromskew /= 2;
    while (h-- > 0) {
	UNROLL2(w, bw = BWmap_[*pp++], *cp++ = *bw++);
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * 8-bit packed samples => RGB
 */
void TIFFRasterImpl::putRGBcontig8bittile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue* Map,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    fromskew *= samplesperpixel_;
    if (Map) {
	while (h-- > 0) {
	    uint32_t x;
	    for (x = w; x-- > 0;) {
		*cp++ = PACK(Map[pp[0]], Map[pp[1]], Map[pp[2]]);
		pp += samplesperpixel_;
	    }
	    pp += fromskew;
	    cp += toskew;
	}
    } else {
	while (h-- > 0) {
	    UNROLL8(w,,
		*cp++ = PACK(pp[0], pp[1], pp[2]);
		pp += samplesperpixel_);
	    cp += toskew;
	    pp += fromskew;
	}
    }
}

/*
 * 16-bit packed samples => RGB
 */
void TIFFRasterImpl::putRGBcontig16bittile(
    uint32_t* cp,
    const u_char* bytes,
    const RGBvalue* Map,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t x;
    const u_short* pp = (const u_short*)bytes;

    fromskew *= samplesperpixel_;
    if (Map) {
	while (h-- > 0) {
	    for (x = w; x-- > 0;) {
		*cp++ = PACK(Map[pp[0]], Map[pp[1]], Map[pp[2]]);
		pp += samplesperpixel_;
	    }
	    cp += toskew;
	    pp += fromskew;
	}
    } else {
	while (h-- > 0) {
	    for (x = w; x-- > 0;) {
		*cp++ = PACK(pp[0] >> 8, pp[1] >> 8, pp[2] >> 8);
		pp += samplesperpixel_;
	    }
	    cp += toskew;
	    pp += fromskew;
	}
    }
}

/*
 * 8-bit unpacked samples => RGB
 */
void TIFFRasterImpl::putRGBseparate8bittile(
    uint32_t* cp,
    const u_char* r, const u_char* g, const u_char* b,
    const RGBvalue* Map,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
)
{
    if (Map) {
	while (h-- > 0) {
	    uint32_t x;
	    for (x = w; x > 0; x--)
		*cp++ = PACK(Map[*r++], Map[*g++], Map[*b++]);
	    SKEW(r, g, b, fromskew);
	    cp += toskew;
	}
    } else {
	while (h-- > 0) {
	    UNROLL8(w,, *cp++ = PACK(*r++, *g++, *b++));
	    SKEW(r, g, b, fromskew);
	    cp += toskew;
	}
    }
}

/*
 * 16-bit unpacked samples => RGB
 */
void TIFFRasterImpl::putRGBseparate16bittile(
    uint32_t* cp,
    const u_char* red, const u_char* green, const u_char* blue,
    const RGBvalue* Map,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    uint32_t x;
    const u_short* r = (const u_short*)red;
    const u_short* g = (const u_short*)green;
    const u_short* b = (const u_short*)blue;

    if (Map) {
	while (h-- > 0) {
	    for (x = w; x > 0; x--)
		*cp++ = PACK(Map[*r++], Map[*g++], Map[*b++]);
	    SKEW(r, g, b, fromskew);
	    cp += toskew;
	}
    } else {
	while (h-- > 0) {
	    for (x = 0; x < w; x++)
		*cp++ = PACK(*r++ >> 8, *g++ >> 8, *b++ >> 8);
	    SKEW(r, g, b, fromskew);
	    cp += toskew;
	}
    }
}

/*
 * 8-bit greyscale => RGB
 */
void TIFFRasterImpl::putRGBgreytile(
    uint32_t* cp,
    const u_char* pp,
    const RGBvalue* Map,
    uint32_t w, uint32_t h,
    int fromskew, int toskew
) {
    while (h-- > 0) {
	uint32_t x;
	for (x = w; x-- > 0;) {
	    RGBvalue c = Map[*pp++];
	    *cp++ = PACK(c,c,c);
	}
	cp += toskew;
	pp += fromskew;
    }
}

/*
 * Select the appropriate conversion routine for packed data.
 */
tileContigRoutineIv TIFFRasterImpl::pickTileContigCase(const RGBvalue*) {
    tileContigRoutineIv put = 0;
    switch (photometric_) {
    case PHOTOMETRIC_RGB:
	if (samplesperpixel_ < 3) {
	    break;
	}
	if (bitspersample_ == 8) {
	    put = &TIFFRasterImpl::putRGBcontig8bittile;
	} else if (bitspersample_ == 16) {
	    put = &TIFFRasterImpl::putRGBcontig16bittile;
	}
	break;
    case PHOTOMETRIC_PALETTE:
	switch (bitspersample_) {
	case 8:	put = &TIFFRasterImpl::put8bitcmaptile; break;
	case 4: put = &TIFFRasterImpl::put4bitcmaptile; break;
	case 2: put = &TIFFRasterImpl::put2bitcmaptile; break;
	case 1: put = &TIFFRasterImpl::put1bitcmaptile; break;
	}
	break;
    case PHOTOMETRIC_MINISWHITE:
    case PHOTOMETRIC_MINISBLACK:
	switch (bitspersample_) {
	case 8:	put = &TIFFRasterImpl::putRGBgreytile; break;
	case 4: put = &TIFFRasterImpl::put4bitbwtile; break;
	case 2: put = &TIFFRasterImpl::put2bitbwtile; break;
	case 1: put = &TIFFRasterImpl::put1bitbwtile; break;
	}
	break;
    }
    return (put);
}

/*
 * Select the appropriate conversion routine for unpacked data.
 *
 * NB: we assume that unpacked single channel data is directed
 *     to the "packed routines.
 */
tileSeparateRoutineIv TIFFRasterImpl::pickTileSeparateCase(const RGBvalue*) {
    if (bitspersample_ == 8) {
	return &TIFFRasterImpl::putRGBseparate8bittile;
    }
    if (bitspersample_ == 16) {
	return &TIFFRasterImpl::putRGBseparate16bittile;
    }
    return 0;
}
