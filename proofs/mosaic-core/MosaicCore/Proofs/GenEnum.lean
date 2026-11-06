import MosaicCore.Proofs.TryFunc

namespace MosaicCore

inductive GTy where
  | base (ty : Ty)
  | enum (variants : List GTy)
  deriving Repr

def encList : List Ty → Ty
  | [] => Ty.unit
  | [t] => Ty.enum t Ty.unit
  | t :: rest => Ty.enum t (encList rest)

mutual
def GTy.lower : GTy → Ty
  | .base ty => ty
  | .enum variants =>
      match variants with
      | [] => Ty.unit
      | _ => encList (GTy.lowerList variants)

def GTy.lowerList : List GTy → List Ty
  | [] => []
  | t :: rest => t.lower :: GTy.lowerList rest
end

def encodeVariant (variants : List Ty) (tag : Nat) (payload : Expr) : Expr :=
  match variants with
  | [] => payload
  | [t] => Expr.variant t Ty.unit false payload
  | t :: rest =>
    if tag = 0 then Expr.variant t (encList rest) false payload
    else Expr.variant t (encList rest) true
      (encodeVariant rest (tag - 1) payload)

inductive GExpr where
  | unit
  | int (n : Int)
  | copy (p : Place)
  | move (p : Place)
  | borrow (mode : Mode) (p : Place)
  | alloc (inner : GExpr)
  | openResource
  | pair (left right : GExpr)
  | variant (variants : List GTy) (tag : Nat) (payload : GExpr)
  | call (callee : Nat) (args : List Expr)
  deriving Repr

namespace GTy

def valid : GTy → Bool
  | .base _ => true
  | .enum variants => !variants.isEmpty

end GTy

namespace GExpr

def lower : GExpr → Expr
  | .unit => .unit
  | .int n => .int n
  | .copy p => .copy p
  | .move p => .move p
  | .borrow mode p => .borrow mode p
  | .alloc inner => .alloc inner.lower
  | .openResource => .openResource
  | .pair left right => .pair left.lower right.lower
  | .variant variants tag payload =>
      encodeVariant (GTy.lowerList variants) tag payload.lower
  | .call callee args => .call callee args

def noBorrow : GExpr → Bool
  | .unit => true
  | .int _ => true
  | .copy _ => true
  | .move _ => true
  | .borrow _ _ => false
  | .alloc inner => inner.noBorrow
  | .openResource => true
  | .pair l r => l.noBorrow && r.noBorrow
  | .variant _ _ payload => payload.noBorrow
  | .call _ args => args.all Expr.noBorrow

def valid : GExpr → Bool
  | .unit => true
  | .int _ => true
  | .copy _ => true
  | .move _ => true
  | .borrow _ _ => true
  | .alloc inner => inner.valid
  | .openResource => true
  | .pair l r => l.valid && r.valid
  | .variant variants tag payload =>
      !variants.isEmpty && variants.all GTy.valid && decide (tag < variants.length) &&
        payload.valid
  | .call _ _ => true

end GExpr

inductive GStmt where
  | base (s : Stmt)
  | seq (first second : GStmt)
  | letIn (x : Var) (init : GExpr) (body : GStmt)
  | cond (test : Place) (thenBranch elseBranch : GStmt)
  | matchEnum (scrutinee : Var) (variants : List GTy)
      (arms : List (Var × Stmt))
  | tryEnum (scrutinee : Var) (okVar : Var) (body : GStmt)
  | whileLoop (test : Place) (body : GStmt)
  | deferIn (cleanup body : GStmt)
  | errDeferIn (cleanup body : GStmt)
  | repeatN (count : Nat) (body : GStmt)
  deriving Repr

namespace GStmt

def lowerArms (scrutinee : Var) :
    List Ty → List (Var × Stmt) → Nat → Stmt × Nat
  | [], _, fresh => (Stmt.skip, fresh)
  | _, [], fresh => (Stmt.skip, fresh)
  | [t], [(v, body)], fresh =>
      (Stmt.matchEnum scrutinee v body v Stmt.skip, fresh)
  | t :: restT, (v, body) :: restArms, fresh =>
      let tail := lowerArms fresh restT restArms (fresh + 1)
      (Stmt.matchEnum scrutinee v body fresh tail.1, tail.2)

def lower (fresh : Nat) : GStmt → Stmt × Nat
  | .base s => (s, fresh)
  | .seq a b =>
      let la := a.lower fresh
      let lb := b.lower la.2
      (Stmt.seq la.1 lb.1, lb.2)
  | .letIn x init body =>
      let lb := body.lower fresh
      (Stmt.letIn x init.lower lb.1, lb.2)
  | .cond test t e =>
      let lt := t.lower fresh
      let le := e.lower lt.2
      (Stmt.cond test lt.1 le.1, le.2)
  | .matchEnum x variants arms =>
      lowerArms x (GTy.lowerList variants) arms fresh
  | .tryEnum x okVar body =>
      let lb := body.lower fresh
      (Stmt.tryEnum x okVar lb.1, lb.2)
  | .whileLoop test body =>
      let lb := body.lower fresh
      (Stmt.whileLoop test lb.1, lb.2)
  | .deferIn cleanup body =>
      let lc := cleanup.lower fresh
      let lb := body.lower lc.2
      (Stmt.deferIn lc.1 lb.1, lb.2)
  | .errDeferIn cleanup body =>
      let lc := cleanup.lower fresh
      let lb := body.lower lc.2
      (Stmt.errDeferIn lc.1 lb.1, lb.2)
  | .repeatN count body =>
      let lb := body.lower fresh
      (Stmt.repeatN count lb.1, lb.2)

def noBorrow : GStmt → Bool
  | .base s => s.noBorrow
  | .seq a b => a.noBorrow && b.noBorrow
  | .letIn _ init body => init.noBorrow && body.noBorrow
  | .cond _ t e => t.noBorrow && e.noBorrow
  | .matchEnum _ _ arms => arms.all fun p => p.2.noBorrow
  | .tryEnum _ _ _ => false
  | .whileLoop _ _ => false
  | .deferIn _ _ => false
  | .errDeferIn _ _ => false
  | .repeatN _ body => body.noBorrow

def cleanupOK : GStmt → Bool
  | .base s => s.cleanupOK
  | .seq a b => a.cleanupOK && b.cleanupOK
  | _ => false

def tryOK (sigs : List Sig) : GStmt → Bool
  | .base s => s.tryOK sigs
  | .seq a b => a.tryOK sigs && b.tryOK sigs
  | .letIn _ init body => init.noBorrow && body.tryOK sigs
  | .cond _ t e => t.noBorrow && e.noBorrow
  | .matchEnum _ _ arms => arms.all fun p => p.2.noBorrow
  | .tryEnum _ _ body => body.tryOK sigs
  | .whileLoop _ _ => false
  | .deferIn cleanup body => cleanup.cleanupOK && body.tryOK sigs
  | .errDeferIn cleanup body => cleanup.cleanupOK && body.tryOK sigs
  | .repeatN _ body => body.noBorrow

def valid : GStmt → Bool
  | .base _ => true
  | .seq a b => a.valid && b.valid
  | .letIn _ init body => init.valid && body.valid
  | .cond _ t e => t.valid && e.valid
  | .matchEnum _ variants arms =>
      !variants.isEmpty && variants.all GTy.valid && variants.length == arms.length
  | .tryEnum _ _ body => body.valid
  | .whileLoop _ body => body.valid
  | .deferIn cleanup body => cleanup.valid && body.valid
  | .errDeferIn cleanup body => cleanup.valid && body.valid
  | .repeatN _ body => body.valid

end GStmt

theorem encodeVariant_noBorrow :
    ∀ (variants : List Ty) (tag : Nat) (payload : Expr),
      payload.noBorrow = true → (encodeVariant variants tag payload).noBorrow = true := by
  intro variants
  induction variants with
  | nil =>
    intro tag payload hp
    simpa [encodeVariant] using hp
  | cons t rest ih =>
    intro tag payload hp
    cases rest with
    | nil =>
      simp [encodeVariant, Expr.noBorrow, hp]
    | cons u rest2 =>
      by_cases htag : tag = 0
      · simp [encodeVariant, Expr.noBorrow, hp, htag]
      · simp [encodeVariant, Expr.noBorrow, hp, htag, ih (tag - 1) payload hp]

theorem GExpr.lower_noBorrow : ∀ e : GExpr, e.noBorrow = true → e.lower.noBorrow = true := by
  intro e
  induction e with
  | unit => simp [GExpr.noBorrow, GExpr.lower, Expr.noBorrow]
  | int _ => simp [GExpr.noBorrow, GExpr.lower, Expr.noBorrow]
  | copy _ => simp [GExpr.noBorrow, GExpr.lower, Expr.noBorrow]
  | move _ => simp [GExpr.noBorrow, GExpr.lower, Expr.noBorrow]
  | borrow _ _ => simp [GExpr.noBorrow]
  | alloc inner ih =>
    intro h
    simp [GExpr.noBorrow] at h
    simp [GExpr.lower, Expr.noBorrow, ih h]
  | openResource => simp [GExpr.noBorrow, GExpr.lower, Expr.noBorrow]
  | pair l r ihl ihr =>
    intro h
    simp [GExpr.noBorrow, Bool.and_eq_true] at h
    simp [GExpr.lower, Expr.noBorrow, ihl h.1, ihr h.2]
  | variant variants tag payload ih =>
    intro h
    simp [GExpr.noBorrow] at h
    simp [GExpr.lower]
    exact encodeVariant_noBorrow (GTy.lowerList variants) tag payload.lower (ih h)
  | call callee args =>
    intro h
    simp only [GExpr.noBorrow] at h
    simp [GExpr.lower, Expr.noBorrow]
    have hlist : ∀ l : List Expr, l.all Expr.noBorrow = true → Expr.listNoBorrow l = true := by
      intro l
      induction l with
      | nil => intro _; rfl
      | cons e rest ihl =>
        intro hl
        simp only [List.all_cons, Bool.and_eq_true] at hl
        simp [Expr.listNoBorrow, Expr.noBorrow, hl.1, ihl hl.2]
    exact hlist args h

theorem Stmt.tryOK_of_noBorrow (sigs : List Sig) :
    ∀ {s : Stmt}, s.noBorrow = true → s.tryOK sigs = true := by
  intro s
  induction s with
  | skip => intro _; rfl
  | seq a b iha ihb =>
    intro h
    simp only [Stmt.noBorrow, Bool.and_eq_true] at h
    simp [Stmt.tryOK, iha h.1, ihb h.2]
  | letIn x init body ihb =>
    intro h
    simp only [Stmt.noBorrow, Bool.and_eq_true] at h
    simp [Stmt.tryOK, h.1, ihb h.2]
  | assign target value =>
    intro h
    simpa [Stmt.tryOK, Stmt.noBorrow] using h
  | cond test t e iht ihe =>
    intro h
    simpa [Stmt.tryOK, Stmt.noBorrow] using h
  | matchEnum x y lt z rt =>
    intro h
    simpa [Stmt.tryOK] using h
  | tryEnum _ _ _ => intro h; simp [Stmt.noBorrow] at h
  | whileLoop _ _ => intro h; simp [Stmt.noBorrow] at h
  | deferIn _ _ => intro h; simp [Stmt.noBorrow] at h
  | errDeferIn _ _ => intro h; simp [Stmt.noBorrow] at h
  | repeatN n body ihb =>
    intro h
    simpa [Stmt.tryOK, Stmt.noBorrow] using h
  | consume _ => intro _; rfl
  | ret value =>
    intro h
    simpa [Stmt.tryOK, Stmt.noBorrow] using h

theorem GStmt.lowerArms_noBorrow :
    ∀ (scrutinee : Var) (tys : List Ty) (arms : List (Var × Stmt)) (fresh : Nat),
      arms.all (fun p => p.2.noBorrow) = true →
      (GStmt.lowerArms scrutinee tys arms fresh).1.noBorrow = true := by
  intro scrutinee tys
  induction tys generalizing scrutinee with
  | nil =>
    intro arms fresh h
    cases arms <;> simp [GStmt.lowerArms, Stmt.noBorrow]
  | cons t rest ih =>
    intro arms fresh h
    cases rest with
    | nil =>
      cases arms with
      | nil => simp [GStmt.lowerArms, Stmt.noBorrow]
      | cons p restArms =>
        obtain ⟨v, body⟩ := p
        have hbody : body.noBorrow = true :=
          List.all_eq_true.mp h (v, body) List.mem_cons_self
        cases restArms with
        | nil =>
          simp [GStmt.lowerArms, Stmt.noBorrow, hbody]
        | cons q rest2 =>
          simp [GStmt.lowerArms, Stmt.noBorrow, hbody]
    | cons u rest2 =>
      cases arms with
      | nil => simp [GStmt.lowerArms, Stmt.noBorrow]
      | cons p restArms =>
        obtain ⟨v, body⟩ := p
        have hbody : body.noBorrow = true :=
          List.all_eq_true.mp h (v, body) List.mem_cons_self
        have hrest : restArms.all (fun q => q.2.noBorrow) = true := by
          apply List.all_eq_true.mpr
          intro q hq
          exact List.all_eq_true.mp h q (List.mem_cons_of_mem _ hq)
        have htail := ih fresh restArms (fresh + 1) hrest
        simp [GStmt.lowerArms, Stmt.noBorrow, hbody, htail]

theorem GStmt.lower_noBorrow :
    ∀ (s : GStmt) (fresh : Nat), s.noBorrow = true →
      (s.lower fresh).1.noBorrow = true := by
  intro s
  induction s with
  | base stmt =>
    intro fresh h
    simpa [GStmt.lower, GStmt.noBorrow] using h
  | seq a b iha ihb =>
    intro fresh h
    simp only [GStmt.noBorrow, Bool.and_eq_true] at h
    have ha := iha fresh h.1
    have hb := ihb (a.lower fresh).2 h.2
    simp [GStmt.lower, Stmt.noBorrow, ha, hb]
  | letIn x init body ihb =>
    intro fresh h
    simp only [GStmt.noBorrow, Bool.and_eq_true] at h
    have hinit := GExpr.lower_noBorrow init h.1
    have hbody := ihb fresh h.2
    simp [GStmt.lower, Stmt.noBorrow, hinit, hbody]
  | cond test t e iht ihe =>
    intro fresh h
    simp only [GStmt.noBorrow, Bool.and_eq_true] at h
    have ht := iht fresh h.1
    have he := ihe (t.lower fresh).2 h.2
    simp [GStmt.lower, Stmt.noBorrow, ht, he]
  | matchEnum x variants arms =>
    intro fresh h
    simpa [GStmt.lower] using
      GStmt.lowerArms_noBorrow x (GTy.lowerList variants) arms fresh h
  | tryEnum _ _ _ => intro fresh h; simp [GStmt.noBorrow] at h
  | whileLoop _ _ => intro fresh h; simp [GStmt.noBorrow] at h
  | deferIn _ _ => intro fresh h; simp [GStmt.noBorrow] at h
  | errDeferIn _ _ => intro fresh h; simp [GStmt.noBorrow] at h
  | repeatN count body ihb =>
    intro fresh h
    simp only [GStmt.noBorrow] at h
    have hb := ihb fresh h
    simp [GStmt.lower, Stmt.noBorrow, hb]

theorem GStmt.lowerArms_tryOK (sigs : List Sig) :
    ∀ (scrutinee : Var) (tys : List Ty) (arms : List (Var × Stmt)) (fresh : Nat),
      arms.all (fun p => p.2.noBorrow) = true →
      (GStmt.lowerArms scrutinee tys arms fresh).1.tryOK sigs = true := by
  intro scrutinee tys arms fresh h
  exact Stmt.tryOK_of_noBorrow sigs
    (GStmt.lowerArms_noBorrow scrutinee tys arms fresh h)

theorem GStmt.lower_cleanupOK :
    ∀ (s : GStmt) (fresh : Nat), s.cleanupOK = true →
      (s.lower fresh).1.cleanupOK = true := by
  intro s
  induction s with
  | base stmt =>
    intro fresh h
    simpa [GStmt.lower, GStmt.cleanupOK] using h
  | seq a b iha ihb =>
    intro fresh h
    simp only [GStmt.cleanupOK, Bool.and_eq_true] at h
    have ha := iha fresh h.1
    have hb := ihb (a.lower fresh).2 h.2
    simp [GStmt.lower, Stmt.cleanupOK, ha, hb]
  | letIn _ _ _ => intro fresh h; simp [GStmt.cleanupOK] at h
  | cond _ _ _ => intro fresh h; simp [GStmt.cleanupOK] at h
  | matchEnum _ _ _ => intro fresh h; simp [GStmt.cleanupOK] at h
  | tryEnum _ _ _ => intro fresh h; simp [GStmt.cleanupOK] at h
  | whileLoop _ _ => intro fresh h; simp [GStmt.cleanupOK] at h
  | deferIn _ _ => intro fresh h; simp [GStmt.cleanupOK] at h
  | errDeferIn _ _ => intro fresh h; simp [GStmt.cleanupOK] at h
  | repeatN _ _ => intro fresh h; simp [GStmt.cleanupOK] at h

theorem GStmt.lower_tryOK (sigs : List Sig) :
    ∀ (s : GStmt) (fresh : Nat), s.tryOK sigs = true →
      (s.lower fresh).1.tryOK sigs = true := by
  intro s
  induction s with
  | base stmt =>
    intro fresh h
    simpa [GStmt.lower, GStmt.tryOK] using h
  | seq a b iha ihb =>
    intro fresh h
    simp only [GStmt.tryOK, Bool.and_eq_true] at h
    have ha := iha fresh h.1
    have hb := ihb (a.lower fresh).2 h.2
    simp [GStmt.lower, Stmt.tryOK, ha, hb]
  | letIn x init body ihb =>
    intro fresh h
    simp only [GStmt.tryOK, Bool.and_eq_true] at h
    have hinit := GExpr.lower_noBorrow init h.1
    have hbody := ihb fresh h.2
    simp [GStmt.lower, Stmt.tryOK, hinit, hbody]
  | cond test t e iht ihe =>
    intro fresh h
    simp only [GStmt.tryOK, Bool.and_eq_true] at h
    have ht := GStmt.lower_noBorrow t fresh h.1
    have he := GStmt.lower_noBorrow e (t.lower fresh).2 h.2
    simp [GStmt.lower, Stmt.tryOK, Stmt.noBorrow, ht, he]
  | matchEnum x variants arms =>
    intro fresh h
    have hall : arms.all (fun p => p.2.noBorrow) = true := by
      simpa only [GStmt.tryOK] using h
    have hnb := GStmt.lowerArms_noBorrow x (GTy.lowerList variants) arms fresh hall
    simp only [GStmt.lower]
    exact Stmt.tryOK_of_noBorrow sigs hnb
  | tryEnum x okVar body ihb =>
    intro fresh h
    simp only [GStmt.tryOK] at h
    have hb := ihb fresh h
    simp [GStmt.lower, Stmt.tryOK, hb]
  | whileLoop _ _ => intro fresh h; simp [GStmt.tryOK] at h
  | deferIn cleanup body ihc ihb =>
    intro fresh h
    simp only [GStmt.tryOK, Bool.and_eq_true] at h
    have hc := GStmt.lower_cleanupOK cleanup fresh h.1
    have hb := ihb (cleanup.lower fresh).2 h.2
    simp [GStmt.lower, Stmt.tryOK, hc, hb]
  | errDeferIn cleanup body ihc ihb =>
    intro fresh h
    simp only [GStmt.tryOK, Bool.and_eq_true] at h
    have hc := GStmt.lower_cleanupOK cleanup fresh h.1
    have hb := ihb (cleanup.lower fresh).2 h.2
    simp [GStmt.lower, Stmt.tryOK, hc, hb]
  | repeatN count body ihb =>
    intro fresh h
    simp only [GStmt.tryOK] at h
    have hb := GStmt.lower_noBorrow body fresh h
    simp [GStmt.lower, Stmt.tryOK, Stmt.noBorrow, hb]

structure GFunc where
  params : List (Var × Ty)
  locals : List (Var × GExpr)
  body : GStmt
  result : GExpr
  deriving Repr

namespace GFunc

def lower (fresh : Nat) (f : GFunc) : Func :=
  { params := f.params
    locals := f.locals.map fun p => (p.1, p.2.lower)
    body := (f.body.lower fresh).1
    result := f.result.lower }

def valid (f : GFunc) : Bool :=
  f.locals.all (fun p => p.2.valid) && f.body.valid && f.result.valid

def noBorrow (f : GFunc) : Bool :=
  f.params.all (fun p => !p.2.hasBorrow) &&
    f.locals.all (fun p => p.2.noBorrow) &&
    f.body.noBorrow && f.result.noBorrow

def tryFragment (sigs : List Sig) (f : GFunc) : Bool :=
  f.params.all (fun p => !p.2.hasBorrow) &&
    f.locals.all (fun p => p.2.noBorrow) &&
    f.body.tryOK sigs && f.result.noBorrow

theorem lower_borrowFree {f : GFunc} {fresh : Nat}
    (h : f.noBorrow = true) :
    BorrowFree (f.lower fresh) := by
  simp only [GFunc.noBorrow, Bool.and_eq_true] at h
  obtain ⟨⟨⟨hparams, hlocals⟩, hbody⟩, hres⟩ := h
  refine ⟨?_, ?_, ?_, ?_⟩
  · intro p hp
    have := List.all_eq_true.mp hparams p hp
    simpa using this
  · intro p hp
    simp only [GFunc.lower, List.mem_map] at hp
    obtain ⟨q, hq, rfl⟩ := hp
    exact GExpr.lower_noBorrow q.2 (List.all_eq_true.mp hlocals q hq)
  · simpa [GFunc.lower] using GStmt.lower_noBorrow f.body fresh hbody
  · simpa [GFunc.lower] using GExpr.lower_noBorrow f.result hres

theorem lower_tryFragment {sigs : List Sig} {f : GFunc} {fresh : Nat}
    (h : f.tryFragment sigs = true) :
    TryFunc sigs (f.lower fresh) := by
  simp only [GFunc.tryFragment, Bool.and_eq_true] at h
  obtain ⟨⟨⟨hparams, hlocals⟩, hbody⟩, hres⟩ := h
  refine ⟨?_, ?_, ?_, ?_⟩
  · intro p hp
    have := List.all_eq_true.mp hparams p hp
    simpa using this
  · intro p hp
    simp only [GFunc.lower, List.mem_map] at hp
    obtain ⟨q, hq, rfl⟩ := hp
    exact GExpr.lower_noBorrow q.2 (List.all_eq_true.mp hlocals q hq)
  · simpa [GFunc.lower] using GStmt.lower_tryOK sigs f.body fresh hbody
  · simpa [GFunc.lower] using GExpr.lower_noBorrow f.result hres

end GFunc

def checkGFunc (sigs : List Sig) (fresh : Nat) (f : GFunc) : Except Err Unit :=
  if f.valid then checkFunc sigs (f.lower fresh) else .error Err.type

theorem gSafety (sigs : List Sig) (fresh : Nat) (f : GFunc)
    (hbf : f.noBorrow = true) (hc : checkGFunc sigs fresh f = .ok ()) :
    ∀ fuel, match run sigs fuel (f.lower fresh).start.config with
      | .stuck _ => False
      | _ => True := by
  unfold checkGFunc at hc
  by_cases hv : f.valid = true
  · simp [hv] at hc
    exact safety sigs (f.lower fresh) (GFunc.lower_borrowFree hbf) hc
  · simp [hv] at hc

theorem gSafety_try (sigs : List Sig) (fresh : Nat) (f : GFunc)
    (htf : f.tryFragment sigs = true) (hc : checkGFunc sigs fresh f = .ok ()) :
    ∀ fuel, match run sigs fuel (f.lower fresh).start.config with
      | .stuck _ => False
      | _ => True := by
  unfold checkGFunc at hc
  by_cases hv : f.valid = true
  · simp [hv] at hc
    exact safety_try sigs (f.lower fresh) (GFunc.lower_tryFragment htf) hc
  · simp [hv] at hc

theorem gNoLeaks (sigs : List Sig) (fresh : Nat) (f : GFunc)
    (hbf : f.noBorrow = true) (hc : checkGFunc sigs fresh f = .ok ())
    (fuel : Nat) (d : Config)
    (hd : run sigs fuel (f.lower fresh).start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 := by
  unfold checkGFunc at hc
  by_cases hv : f.valid = true
  · simp [hv] at hc
    exact no_leaks sigs (f.lower fresh) (GFunc.lower_borrowFree hbf) hc fuel d hd
  · simp [hv] at hc

theorem gNoLeaks_try (sigs : List Sig) (fresh : Nat) (f : GFunc)
    (htf : f.tryFragment sigs = true) (hc : checkGFunc sigs fresh f = .ok ())
    (fuel : Nat) (d : Config)
    (hd : run sigs fuel (f.lower fresh).start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 := by
  unfold checkGFunc at hc
  by_cases hv : f.valid = true
  · simp [hv] at hc
    exact no_leaks_try sigs (f.lower fresh) (GFunc.lower_tryFragment htf) hc fuel d hd
  · simp [hv] at hc

end MosaicCore
