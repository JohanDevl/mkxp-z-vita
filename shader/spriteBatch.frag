
/* sprite.frag without the effects that need a draw of their own; the opacity
 * comes with the vertices. */
uniform sampler2D texture;

uniform lowp vec4 tone;
uniform lowp vec4 color;

varying vec2 v_texCoord;
varying lowp vec4 v_color;

const vec3 lumaF = vec3(.299, .587, .114);

void main()
{
	vec4 frag = texture2D(texture, v_texCoord);

	float luma = dot(frag.rgb, lumaF);
	frag.rgb = mix(frag.rgb, vec3(luma), tone.w);
	frag.rgb += tone.rgb;
	frag.a *= v_color.a;
	frag.rgb = mix(frag.rgb, color.rgb, color.a);

	gl_FragColor = frag;
}
