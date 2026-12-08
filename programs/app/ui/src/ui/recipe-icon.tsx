// A recipe's icon, the stock's own picture of it: the panel's 80 px white PNGs (../../../../screen/art/icons/Recipes,
// RecipeIcon.qml's images [firmware]), brought in by vite.config.ts's @art. Each is drawn as a mask, so that it takes
// the colour of the text around it in either theme, as the panel paints its images in a colour of its own.
import bottomless from "@art/Bottomless-80px_Portafilter_white.png";
import doubleCup from "@art/Double-80px_Cup_white.png";
import doubleLongCup from "@art/Double-Long-80px_Cup_white.png";
import doublePortafilter from "@art/Double-80px_Portafilter_white.png";
import singleCup from "@art/Single-80px_Cup_white.png";
import singleLongCup from "@art/Single-Long-80px_Cup_white.png";
import singlePortafilter from "@art/Single-80px_Portafilter_white.png";

// recipe.cpp's recipe_icon: a cup of a long shot's type is the long cup.
function picture(icon: string, type: string): string | null {
  const long = type === "SingleLongShot" || type === "DoubleLongShot";
  switch (icon) {
    case "BottomlessCup": return bottomless;
    case "DoubleCup": return long ? doubleLongCup : doubleCup;
    case "DoublePortafilter": return doublePortafilter;
    case "SingleCup": return long ? singleLongCup : singleCup;
    case "SinglePortafilter": return singlePortafilter;
    default: return null;
  }
}

// SIZE in rem; LABEL its words for a screen reader, none when the words are beside it.
export function RecipeIcon({ icon, type, size, label, class: cls = "" }: { icon: string; type: string; size: number; label?: string; class?: string }) {
  const src = picture(icon, type);
  const box = { width: `${size}rem`, height: `${size}rem` };
  if (!src) return <span class={`inline-block shrink-0 ${cls}`} style={box} aria-hidden="true" />;
  return (
    <span
      class={`inline-block shrink-0 bg-current ${cls}`}
      style={{ ...box, maskImage: `url(${src})`, maskSize: "contain", maskRepeat: "no-repeat", maskPosition: "center" }}
      {...(label ? { role: "img", "aria-label": label } : { "aria-hidden": "true" })}
    />
  );
}
