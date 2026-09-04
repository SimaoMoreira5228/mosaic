import MosaicCore.Value

namespace MosaicCore

abbrev Cnt := Addr → Nat

namespace Cnt

instance : Add Cnt := ⟨fun f g a => f a + g a⟩

instance : OfNat Cnt 0 := ⟨fun _ => 0⟩

def one (a : Addr) : Cnt := fun b => if b = a then 1 else 0

@[simp] theorem add_apply (f g : Cnt) (a : Addr) : (f + g) a = f a + g a := rfl

@[simp] theorem zero_apply (a : Addr) : (0 : Cnt) a = 0 := rfl

@[simp] theorem one_apply (a b : Addr) : one a b = if b = a then 1 else 0 := rfl

theorem ext {f g : Cnt} (h : ∀ a, f a = g a) : f = g := funext h

theorem add_comm (f g : Cnt) : f + g = g + f := ext fun a => by simp [Nat.add_comm]

theorem add_assoc (f g h : Cnt) : f + g + h = f + (g + h) :=
  ext fun a => by simp [Nat.add_assoc]

theorem add_zero (f : Cnt) : f + 0 = f := ext fun a => by simp

theorem zero_add (f : Cnt) : 0 + f = f := ext fun a => by simp

theorem add_left_comm (f g h : Cnt) : f + (g + h) = g + (f + h) :=
  ext fun a => by simp; omega

end Cnt

def Mem.erase (m : Mem) (n : Cnt) : Mem :=
  fun a => if 0 < n a then none else m a

@[simp] theorem Mem.erase_apply (m : Mem) (n : Cnt) (a : Addr) :
    m.erase n a = if 0 < n a then none else m a := rfl

@[simp] theorem Mem.set_apply (m : Mem) (a b : Addr) (v : Option Val) :
    m.set a v b = if b = a then v else m b := rfl

end MosaicCore
