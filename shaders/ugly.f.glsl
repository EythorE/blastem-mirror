
uniform sampler2D textures[2];
uniform mediump vec2 texsize;

varying mediump vec2 texcoord;

void main()
{
	mediump float x = (floor(texcoord.x * texsize.x) + 0.5)/texsize.x;
	mediump float y = (floor(texcoord.y * texsize.y) + 0.5)/texsize.y;
	
	mediump float ymix = sin(texcoord.y * texsize.y * 6.283185307);
	gl_FragColor = ymix > 0.0 ? texture2D(textures[0], vec2(x,y)) : texture2D(textures[1], vec2(x, y));
}
