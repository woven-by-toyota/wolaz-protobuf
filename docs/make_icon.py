# Builds wolaz-light.svg and wolaz-dark.svg: a square icon reading
#   WO
#   LAZ
# in Liberation Sans Bold (metric-compatible with Arial), as outlines, inside a
# thick Toyota Red rounded border, on two translucent panels: the top half a
# little stronger, the bottom half a little weaker. WO is set a little larger
# than LAZ. The letters are all one color; red is only the border.
import math
import sys
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.boundsPen import BoundsPen

FONT = '/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf'
SIZE = 512.0
BORDER = 36.0                  # border stroke width
RADIUS = 104.0                 # outer corner radius
INNER = BORDER                 # inner edge of the border
INNER_R = RADIUS - BORDER      # inner corner radius
TRACK = 60                     # letter spacing, font units
CAP_TOP, CAP_BOTTOM = 156.0, 122.0   # cap heights: WO a little larger than LAZ
# The A's crossbar, from its outline: bottom (471, 360)-(1008, 360),
# top (537, 582)-(942, 582).
A_BAR = [(471, 360), (1008, 360), (942, 582), (537, 582)]

font = TTFont(FONT)
glyphs = font.getGlyphSet()
cmap = font.getBestCmap()


def layout(text, cap, centre_y):
    """The word's letters as SVG paths, centred on (SIZE/2, centre_y)."""
    s = cap / 1409.0
    # Ink extent in font units, from the first letter's ink to the last's.
    x, pieces = 0, []
    for ch in text:
        name = cmap[ord(ch)]
        pieces.append((ch, name, x))
        x += font['hmtx'][name][0] + TRACK
    first_ink = font['glyf'][pieces[0][1]].xMin
    last = pieces[-1]
    last_ink = last[2] + font['glyf'][last[1]].xMax
    ink_w = (last_ink - first_ink) * s
    left = SIZE / 2 - ink_w / 2 - first_ink * s
    baseline = centre_y + cap / 2
    paths, bar = [], None
    for ch, name, gx in pieces:
        pen = SVGPathPen(glyphs)
        glyphs[name].draw(TransformPen(pen, (s, 0, 0, -s, left + gx * s, baseline)))
        paths.append((ch, pen.getCommands()))
        if ch == 'A':
            bar = ' '.join('%.2f,%.2f' % (left + (gx + bx) * s, baseline - by * s)
                           for bx, by in A_BAR)
    return paths, bar, ink_w


mid = SIZE / 2
top_paths, _, top_w = layout('WO', CAP_TOP, (INNER + mid) / 2 + 6)
bottom_paths, bar, bottom_w = layout('LAZ', CAP_BOTTOM, (mid + SIZE - INNER) / 2 - 6)


# Light falls from above: a soft highlight on each top corner of the border,
# and a little shade along its bottom edge.
HIGHLIGHT_OPACITY = 0.60
# Each highlight is a narrow shine across the border at a top corner, along
# the corner's diagonal from its inside edge to its outside edge:
# HIGHLIGHT_RADIUS is how far it reaches along the diagonal, HIGHLIGHT_WIDTH
# how wide it is across it, along the curve of the border.
HIGHLIGHT_RADIUS = 120.0
HIGHLIGHT_WIDTH = 32.0
SHADE_OPACITY = 0.28


def svg(label, letters, red, top_panel, bottom_panel, top_opacity, bottom_opacity):
    o = []
    o.append('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" '
             'role="img" aria-labelledby="title">' % (SIZE, SIZE, SIZE, SIZE))
    o.append('  <title id="title">WOLAZ</title>')
    o.append('  <!--')
    o.append('    Wolaz icon, %s.' % label)
    o.append('    Letters: Liberation Sans Bold (metric-compatible with Arial), as outlines.')
    o.append('    Colors from the Woven by Toyota Brand Guidelines, "Color Palette":')
    o.append('      %s  letters' % letters)
    o.append('      %s  Toyota Red: the border, with soft highlights on its top' % red)
    o.append('               corners and a little shade along its bottom edge')
    o.append('    Panels: %s at %d%% opacity (top), %s at %d%% (bottom).'
             % (top_panel, round(top_opacity * 100), bottom_panel,
                round(bottom_opacity * 100)))
    o.append('  -->')
    o.append('  <defs>')
    # Centred where the corner's diagonal crosses the middle of the border.
    arc = RADIUS - BORDER / 2
    corner = RADIUS - arc / math.sqrt(2.0)
    for name, cx, angle in (('highlight-left', corner, 45),
                            ('highlight-right', SIZE - corner, -45)):
        o.append('    <radialGradient id="%s" cx="0" cy="0" r="1" gradientUnits="userSpaceOnUse" '
                 'gradientTransform="translate(%.2f %.2f) rotate(%d) scale(%g %g)">'
                 % (name, cx, corner, angle, HIGHLIGHT_RADIUS, HIGHLIGHT_WIDTH))
        o.append('      <stop offset="0" stop-color="#FFFFFF" stop-opacity="%.2f"/>' % HIGHLIGHT_OPACITY)
        o.append('      <stop offset="1" stop-color="#FFFFFF" stop-opacity="0"/>')
        o.append('    </radialGradient>')
    o.append('    <linearGradient id="shade" x1="0" y1="%g" x2="0" y2="%g" gradientUnits="userSpaceOnUse">'
             % (SIZE - RADIUS * 1.2, SIZE))
    o.append('      <stop offset="0" stop-color="#000000" stop-opacity="0"/>')
    o.append('      <stop offset="1" stop-color="#000000" stop-opacity="%.2f"/>' % SHADE_OPACITY)
    o.append('    </linearGradient>')
    o.append('    <clipPath id="inside">')
    o.append('      <rect x="%g" y="%g" width="%g" height="%g" rx="%g"/>'
             % (INNER, INNER, SIZE - 2 * INNER, SIZE - 2 * INNER, INNER_R))
    o.append('    </clipPath>')
    o.append('  </defs>')
    o.append('  <g clip-path="url(#inside)">')
    o.append('    <rect x="0" y="0" width="%g" height="%g" fill="%s" fill-opacity="%.2f"/>'
             % (SIZE, mid, top_panel, top_opacity))
    o.append('    <rect x="0" y="%g" width="%g" height="%g" fill="%s" fill-opacity="%.2f"/>'
             % (mid, SIZE, mid, bottom_panel, bottom_opacity))
    o.append('  </g>')
    # The border, then its highlights and shade painted as the same stroke, so
    # they cover exactly the border and nothing inside it.
    for paint in (red, 'url(#highlight-left)', 'url(#highlight-right)', 'url(#shade)'):
        o.append('  <rect x="%g" y="%g" width="%g" height="%g" rx="%g" fill="none" stroke="%s" '
                 'stroke-width="%g"/>'
                 % (BORDER / 2, BORDER / 2, SIZE - BORDER, SIZE - BORDER, RADIUS - BORDER / 2,
                    paint, BORDER))
    o.append('  <g fill="%s">' % letters)
    for ch, d in top_paths + bottom_paths:
        o.append('    <path d="%s"/>  <!-- %s -->' % (d, ch))
    o.append('  </g>')
    o.append('</svg>')
    return '\n'.join(o) + '\n'


repo = sys.argv[1]
open(repo + '/wolaz-light.svg', 'w').write(
    svg('dark gray letters, for light backgrounds', '#2B2D31', '#EB0A1E',
        '#BBBBBB', '#BBBBBB', 0.60, 0.35))
open(repo + '/wolaz-dark.svg', 'w').write(
    svg('white letters, for dark backgrounds', '#FFFFFF', '#FF0A20',
        '#53555C', '#333333', 0.60, 0.35))
print('WO ink width %.0f, LAZ ink width %.0f, inner width %.0f'
      % (top_w, bottom_w, SIZE - 2 * INNER))
